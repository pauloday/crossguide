package com.crossguide.simulator;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Arrays;
import java.util.List;
import java.util.zip.Deflater;

/**
 * Writes firmware to an ESP32-S31 over its USB serial port, as Espressif's esptool does: reset into the download mode
 * of the chip's ROM, load the flasher stub into RAM, then send the image compressed and compare checksums.
 * No Android classes, so that it can be tested on a computer (android/test).
 */
final class EspFlasher {
    /** One open connection. */
    interface Port {
        /** Bytes read, 0 when none came in time. Throws when the reader is gone. */
        int read(byte[] into, int timeoutMs) throws IOException;

        void write(byte[] data) throws IOException;

        void setLines(boolean dtr, boolean rts) throws IOException;

        void close();
    }

    interface PortSource {
        /** Waits for the reader, which can drop off USB for a moment when it resets. */
        Port open() throws IOException;
    }

    interface Listener {
        /** Bytes written so far. */
        void onProgress(int written, int total);
    }

    /** The chip answered, but not as it should. */
    static final class ProtocolException extends IOException {
        ProtocolException(String message) {
            super(message);
        }
    }

    static final class Stub {
        byte[] text;
        int textStart;
        byte[] data;
        int dataStart;
        int entry;
    }

    static final int CHIP_ID = 32;  // ESP32-S31
    private static final int FLASH_SIZE = 16 * 1024 * 1024;

    private static final int FLASH_DEFL_BEGIN = 0x10;
    private static final int FLASH_DEFL_DATA = 0x11;
    private static final int FLASH_DEFL_END = 0x12;
    private static final int FLASH_MD5 = 0x13;
    private static final int GET_SECURITY_INFO = 0x14;
    private static final int MEM_BEGIN = 0x05;
    private static final int MEM_END = 0x06;
    private static final int MEM_DATA = 0x07;
    private static final int SYNC = 0x08;
    private static final int WRITE_REG = 0x09;
    private static final int READ_REG = 0x0A;
    private static final int SPI_SET_PARAMS = 0x0B;

    private static final int RAM_BLOCK = 0x800;  // what the ROM takes over either of the chip's USB ports
    private static final int FLASH_BLOCK = 0x4000;

    // The low-power watchdogs keep running through a USB reset and would restart the chip while it is written.
    private static final int WDT_CONFIG = 0x20801000;
    private static final int WDT_PROTECT = 0x20801018;
    private static final int SWD_CONFIG = 0x2080101C;
    private static final int SWD_PROTECT = 0x20801020;
    private static final int WDT_KEY = 0x50D83AA1;
    private static final int SWD_AUTO_FEED = 1 << 18;

    private static final int TIMEOUT = 3000;
    // One compressed block can hold much more flash than its own size.
    private static final int WRITE_TIMEOUT = 60000;

    private final PortSource source;
    private final Stub stub;
    private Port port;
    private boolean stubRunning;

    private final byte[] input = new byte[16384];
    private int inputAt;
    private int inputEnd;

    EspFlasher(PortSource source, Stub stub) {
        this.source = source;
        this.stub = stub;
    }

    void flash(List<Firmware.Part> parts, Listener listener) throws IOException {
        int total = 0;
        for (Firmware.Part part : parts) total += part.data.length;
        try {
            connect();
            checkChip();
            if (!stubRunning) {
                stopWatchdogs();
                startStub();
            }
            command("set the flash size", SPI_SET_PARAMS,
                    ints(0, FLASH_SIZE, 64 * 1024, 4 * 1024, 256, 0xFFFF), 0, 0, TIMEOUT);
            int done = 0;
            for (Firmware.Part part : parts) {
                write(part, done, total, listener);
                verify(part);
                done += part.data.length;
            }
            restart();
        } finally {
            if (port != null) port.close();
            port = null;
        }
    }

    // Connecting

    private void connect() throws IOException {
        IOException last = null;
        for (int attempt = 0; attempt < 7; ++attempt) {
            if (port == null) {
                port = source.open();
                forgetInput();
                stubRunning = false;
            }
            try {
                // Already waiting when the reader was turned on with BOOT held, or dropped off USB when it was reset.
                if (sync(2) && !stubRunning) return;
                resetToDownload();
                if (sync(5)) return;
                last = new ProtocolException("the reader does not answer");
            } catch (ProtocolException e) {
                last = e;
            } catch (IOException e) {
                last = e;
                port.close();
                port = null;
                pause(500);
            }
        }
        throw last;
    }

    /** The reset sequence of the chip's own USB serial port. */
    private void resetToDownload() throws IOException {
        port.setLines(false, false);
        pause(100);
        port.setLines(true, false);
        pause(100);
        port.setLines(true, true);
        port.setLines(false, true);
        pause(100);
        port.setLines(false, false);
        pause(50);
    }

    private void restart() {
        try {
            port.setLines(false, true);
            pause(200);
            port.setLines(false, false);
        } catch (IOException e) {
            // The port can go with the reset. The firmware is written and checked by now.
        }
    }

    private boolean sync(int tries) throws IOException {
        byte[] hello = new byte[36];
        Arrays.fill(hello, (byte) 0x55);
        hello[0] = 0x07;
        hello[1] = 0x07;
        hello[2] = 0x12;
        hello[3] = 0x20;
        for (int i = 0; i < tries; ++i) {
            drain();
            send(SYNC, hello, 0);
            Reply reply = receive(SYNC, 100);
            if (reply != null) {
                // The ROM answers eight times, with a value that is not 0; a stub still running from before with 0.
                boolean zero = reply.value == 0;
                for (int more = 0; more < 7 && reply != null; ++more) {
                    reply = receive(SYNC, 100);
                    if (reply != null) zero &= reply.value == 0;
                }
                stubRunning = zero;
                return true;
            }
            pause(50);
        }
        return false;
    }

    private void checkChip() throws IOException {
        byte[] info = command("read the chip type", GET_SECURITY_INFO, new byte[0], 0, 20, TIMEOUT);
        ByteBuffer in = ByteBuffer.wrap(info).order(ByteOrder.LITTLE_ENDIAN);
        int flags = in.getInt(0);
        int encryption = info[4] & 0xFF;
        int chip = in.getInt(12);
        if (chip != CHIP_ID) throw new ProtocolException("this is another device (chip " + chip + ")");
        boolean encrypted = Integer.bitCount(encryption) % 2 == 1;
        if ((flags & 0x5) != 0 || encrypted) throw new ProtocolException("this reader is locked to its maker's firmware");
    }

    private void stopWatchdogs() throws IOException {
        writeRegister(WDT_PROTECT, WDT_KEY);
        writeRegister(WDT_CONFIG, 0);
        writeRegister(WDT_PROTECT, 0);
        writeRegister(SWD_PROTECT, WDT_KEY);
        send(READ_REG, ints(SWD_CONFIG), 0);
        Reply reply = receive(READ_REG, TIMEOUT);
        if (reply == null) throw new ProtocolException("cannot read the watchdog: no answer");
        writeRegister(SWD_CONFIG, reply.value | SWD_AUTO_FEED);
        writeRegister(SWD_PROTECT, 0);
    }

    private void writeRegister(int address, int value) throws IOException {
        command("stop the watchdog", WRITE_REG, ints(address, value, -1, 0), 0, 0, TIMEOUT);
    }

    private void startStub() throws IOException {
        load(stub.text, stub.textStart);
        load(stub.data, stub.dataStart);
        // The answer can be lost when the stub takes over: its greeting is what counts.
        send(MEM_END, ints(0, stub.entry), 0);
        long end = System.nanoTime() + TIMEOUT * 1000000L;
        byte[] hello = {'O', 'H', 'A', 'I'};
        while (System.nanoTime() < end) {
            byte[] packet = readPacket(TIMEOUT);
            if (packet == null) break;
            if (Arrays.equals(packet, hello)) {
                stubRunning = true;
                return;
            }
        }
        throw new ProtocolException("the flash program did not start");
    }

    private void load(byte[] data, int address) throws IOException {
        int blocks = (data.length + RAM_BLOCK - 1) / RAM_BLOCK;
        command("load the flash program", MEM_BEGIN, ints(data.length, blocks, RAM_BLOCK, address), 0, 0, TIMEOUT);
        for (int i = 0; i < blocks; ++i) {
            byte[] block = Arrays.copyOfRange(data, i * RAM_BLOCK, Math.min(data.length, (i + 1) * RAM_BLOCK));
            command("load the flash program", MEM_DATA, join(ints(block.length, i, 0, 0), block), checksum(block), 0,
                    TIMEOUT);
        }
    }

    // Writing

    private void write(Firmware.Part part, int before, int total, Listener listener) throws IOException {
        byte[] packed = deflate(part.data);
        int blocks = (packed.length + FLASH_BLOCK - 1) / FLASH_BLOCK;
        // Before the reader's first copy is erased, so that a failure is known to have left it broken.
        listener.onProgress(before, total);
        command("start writing", FLASH_DEFL_BEGIN, ints(part.data.length, blocks, FLASH_BLOCK, part.address, 0), 0, 0,
                TIMEOUT);
        for (int i = 0; i < blocks; ++i) {
            int end = Math.min(packed.length, (i + 1) * FLASH_BLOCK);
            byte[] block = Arrays.copyOfRange(packed, i * FLASH_BLOCK, end);
            command("write", FLASH_DEFL_DATA, join(ints(block.length, i, 0, 0), block), checksum(block), 0,
                    WRITE_TIMEOUT);
            listener.onProgress(before + (int) ((long) part.data.length * end / packed.length), total);
        }
        // Blocks are answered before they are written; this once the last one is.
        command("finish writing", FLASH_DEFL_END, ints(1), 0, 0, WRITE_TIMEOUT);
    }

    private void verify(Firmware.Part part) throws IOException {
        byte[] sum = command("check what was written", FLASH_MD5, ints(part.address, part.data.length, 0, 0), 0, 16,
                WRITE_TIMEOUT);
        try {
            byte[] expected = MessageDigest.getInstance("MD5").digest(part.data);
            if (!Arrays.equals(sum, expected)) throw new ProtocolException("what was written does not match the file");
        } catch (NoSuchAlgorithmException e) {
            throw new IOException(e);
        }
    }

    private static byte[] deflate(byte[] data) {
        Deflater deflater = new Deflater(9);
        deflater.setInput(data);
        deflater.finish();
        ByteArrayOutputStream out = new ByteArrayOutputStream(data.length / 2);
        byte[] buffer = new byte[65536];
        while (!deflater.finished()) out.write(buffer, 0, deflater.deflate(buffer));
        deflater.end();
        return out.toByteArray();
    }

    // Commands and SLIP packets

    private static final class Reply {
        int value;
        byte[] data;
    }

    /** Sends a command and returns the first `length` bytes of the answer. */
    private byte[] command(String what, int op, byte[] data, int checksum, int length, int timeoutMs)
            throws IOException {
        send(op, data, checksum);
        Reply reply = receive(op, timeoutMs);
        if (reply == null) throw new ProtocolException("cannot " + what + ": no answer");
        if (reply.data.length < length + 2) throw new ProtocolException("cannot " + what + ": short answer");
        if (reply.data[length] != 0) {
            throw new ProtocolException("cannot " + what + ": error " + (reply.data[length + 1] & 0xFF));
        }
        return Arrays.copyOf(reply.data, length);
    }

    private void send(int op, byte[] data, int checksum) throws IOException {
        ByteBuffer packet = ByteBuffer.allocate(8 + data.length).order(ByteOrder.LITTLE_ENDIAN);
        packet.put((byte) 0).put((byte) op).putShort((short) data.length).putInt(checksum).put(data);
        ByteArrayOutputStream out = new ByteArrayOutputStream(packet.capacity() * 2 + 2);
        out.write(0xC0);
        for (byte b : packet.array()) {
            if (b == (byte) 0xC0) {
                out.write(0xDB);
                out.write(0xDC);
            } else if (b == (byte) 0xDB) {
                out.write(0xDB);
                out.write(0xDD);
            } else {
                out.write(b);
            }
        }
        out.write(0xC0);
        port.write(out.toByteArray());
    }

    /** The answer to `op`; others, and what the reader logs, are skipped. null when none came in time. */
    private Reply receive(int op, int timeoutMs) throws IOException {
        long end = System.nanoTime() + timeoutMs * 1000000L;
        while (true) {
            int left = (int) ((end - System.nanoTime()) / 1000000L);
            byte[] packet = left > 0 ? readPacket(left) : null;
            if (packet == null) return null;
            if (packet.length < 8 || packet[0] != 1 || (packet[1] & 0xFF) != op) continue;
            Reply reply = new Reply();
            reply.value = ByteBuffer.wrap(packet).order(ByteOrder.LITTLE_ENDIAN).getInt(4);
            reply.data = Arrays.copyOfRange(packet, 8, packet.length);
            return reply;
        }
    }

    private byte[] readPacket(int timeoutMs) throws IOException {
        long end = System.nanoTime() + timeoutMs * 1000000L;
        ByteArrayOutputStream packet = null;
        boolean escaped = false;
        while (true) {
            while (inputAt < inputEnd) {
                int b = input[inputAt++] & 0xFF;
                if (b == 0xC0) {
                    if (packet != null && packet.size() > 0) return packet.toByteArray();
                    packet = new ByteArrayOutputStream();
                } else if (packet != null) {
                    if (escaped) {
                        packet.write(b == 0xDC ? 0xC0 : b == 0xDD ? 0xDB : b);
                        escaped = false;
                    } else if (b == 0xDB) {
                        escaped = true;
                    } else {
                        packet.write(b);
                    }
                }
            }
            int left = (int) ((end - System.nanoTime()) / 1000000L);
            if (left <= 0) return null;
            inputAt = 0;
            inputEnd = port.read(input, left);
        }
    }

    private void drain() throws IOException {
        long end = System.nanoTime() + 300 * 1000000L;  // a reader that keeps logging must not hold this up
        while (port.read(input, 10) > 0 && System.nanoTime() < end) {
        }
        forgetInput();
    }

    private void forgetInput() {
        inputAt = inputEnd = 0;
    }

    private static int checksum(byte[] data) {
        int sum = 0xEF;
        for (byte b : data) sum ^= b & 0xFF;
        return sum;
    }

    private static byte[] ints(int... values) {
        ByteBuffer out = ByteBuffer.allocate(4 * values.length).order(ByteOrder.LITTLE_ENDIAN);
        for (int value : values) out.putInt(value);
        return out.array();
    }

    private static byte[] join(byte[] a, byte[] b) {
        byte[] both = Arrays.copyOf(a, a.length + b.length);
        System.arraycopy(b, 0, both, a.length, b.length);
        return both;
    }

    private static void pause(int ms) throws IOException {
        try {
            Thread.sleep(ms);
        } catch (InterruptedException e) {
            throw new IOException(e);
        }
    }
}
