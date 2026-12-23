package com.crossguide.simulator;

import java.io.IOException;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.nio.file.Files;
import java.nio.file.Paths;

/** Flashes a file to the stand-in chip of flash_test.py: port, stub, file, [full image]. */
final class FlashTest {
    public static void main(String[] args) throws Exception {
        int number = Integer.parseInt(args[0]);
        byte[] full = args.length > 3 ? Files.readAllBytes(Paths.get(args[3])) : null;
        EspFlasher.Stub stub = FlasherStub.read(Files.newInputStream(Paths.get(args[1])));
        EspFlasher flasher = new EspFlasher(() -> new SocketPort(number), stub);
        int[] last = {0};
        flasher.flash(Firmware.read(Files.readAllBytes(Paths.get(args[2])), full), (written, total) -> {
            if (written < last[0] || written > total) throw new IllegalStateException("progress");
            last[0] = written;
        });
        System.out.println("written " + last[0]);
    }

    private static final class SocketPort implements EspFlasher.Port {
        private final Socket socket;

        SocketPort(int number) throws IOException {
            socket = new Socket("127.0.0.1", number);
        }

        @Override
        public int read(byte[] into, int timeoutMs) throws IOException {
            socket.setSoTimeout(Math.max(1, timeoutMs));
            try {
                int n = socket.getInputStream().read(into);
                if (n < 0) throw new IOException("gone");
                return n;
            } catch (SocketTimeoutException e) {
                return 0;
            }
        }

        @Override
        public void write(byte[] data) throws IOException {
            socket.getOutputStream().write(data);
        }

        /** Sent as a byte the protocol never starts with, for the stand-in chip to follow. */
        @Override
        public void setLines(boolean dtr, boolean rts) throws IOException {
            socket.getOutputStream().write(0xF0 | (dtr ? 1 : 0) | (rts ? 2 : 0));
        }

        @Override
        public void close() {
            try {
                socket.close();
            } catch (IOException e) {
                // nothing left to close
            }
        }
    }
}
