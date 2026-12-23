package com.crossguide.simulator;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.hardware.usb.UsbConstants;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbDeviceConnection;
import android.hardware.usb.UsbEndpoint;
import android.hardware.usb.UsbInterface;
import android.hardware.usb.UsbManager;
import android.os.Build;

import java.io.IOException;

/** A reader on the phone's USB port, seen as the serial port of its chip. */
final class UsbReader implements EspFlasher.PortSource {
    static final String ACTION_PERMISSION = "com.crossguide.simulator.USB_PERMISSION";

    private static final int ESPRESSIF = 0x303A;
    private static final int OPEN_TIMEOUT_MS = 30000;
    private static final int WRITE_TIMEOUT_MS = 10000;

    private final Context context;
    private final UsbManager usb;

    UsbReader(Context context) {
        this.context = context;
        usb = context.getSystemService(UsbManager.class);
    }

    boolean isConnected() {
        return find() != null;
    }

    private UsbDevice find() {
        for (UsbDevice device : usb.getDeviceList().values()) {
            if (device.getVendorId() == ESPRESSIF && serialData(device) != null) return device;
        }
        return null;
    }

    private static UsbInterface serialData(UsbDevice device) {
        for (int i = 0; i < device.getInterfaceCount(); ++i) {
            UsbInterface face = device.getInterface(i);
            if (face.getInterfaceClass() == UsbConstants.USB_CLASS_CDC_DATA && face.getEndpointCount() >= 2) return face;
        }
        return null;
    }

    /** Waits for the reader, and for the person to allow the app to use it. */
    @Override
    public EspFlasher.Port open() throws IOException {
        long end = System.nanoTime() + OPEN_TIMEOUT_MS * 1000000L;
        String asked = null;
        while (System.nanoTime() < end) {
            UsbDevice device = find();
            if (device != null && usb.hasPermission(device)) {
                Port port = Port.open(usb, device);
                if (port != null) return port;
            } else if (device != null && !device.getDeviceName().equals(asked)) {
                asked = device.getDeviceName();
                ask(device);
            }
            try {
                Thread.sleep(200);
            } catch (InterruptedException e) {
                throw new IOException(e);
            }
        }
        throw new IOException(asked == null ? "no reader found" : "the app may not use the reader");
    }

    private void ask(UsbDevice device) {
        // Android adds its answer to the intent, so it has to be mutable.
        int flags = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S ? PendingIntent.FLAG_MUTABLE : 0;
        Intent answer = new Intent(ACTION_PERMISSION).setPackage(context.getPackageName());
        usb.requestPermission(device, PendingIntent.getBroadcast(context, 0, answer, flags));
    }

    private static final class Port implements EspFlasher.Port {
        private final UsbDeviceConnection connection;
        private final int control;
        private UsbEndpoint in;
        private UsbEndpoint out;

        private Port(UsbDeviceConnection connection, int control) {
            this.connection = connection;
            this.control = control;
        }

        static Port open(UsbManager usb, UsbDevice device) {
            UsbDeviceConnection connection = usb.openDevice(device);
            if (connection == null) return null;
            UsbInterface data = serialData(device);
            int control = 0;
            // Android's own driver may hold them.
            boolean claimed = connection.claimInterface(data, true);
            for (int i = 0; i < device.getInterfaceCount(); ++i) {
                UsbInterface face = device.getInterface(i);
                if (face.getInterfaceClass() != UsbConstants.USB_CLASS_COMM) continue;
                control = face.getId();
                claimed &= connection.claimInterface(face, true);
            }
            Port port = new Port(connection, control);
            for (int i = 0; i < data.getEndpointCount(); ++i) {
                UsbEndpoint end = data.getEndpoint(i);
                if (end.getType() != UsbConstants.USB_ENDPOINT_XFER_BULK) continue;
                if (end.getDirection() == UsbConstants.USB_DIR_IN) {
                    port.in = end;
                } else {
                    port.out = end;
                }
            }
            if (claimed && port.in != null && port.out != null) return port;
            connection.close();
            return null;
        }

        @Override
        public int read(byte[] into, int timeoutMs) throws IOException {
            long start = System.nanoTime();
            // 0 would wait for ever.
            int n = connection.bulkTransfer(in, into, into.length, Math.max(1, timeoutMs));
            if (n >= 0) return n;
            // Out of time and out of reach look the same here; only the first takes that long, or leaves it answering.
            if (System.nanoTime() - start < timeoutMs * 1000000L / 2) checkPresent();
            return 0;
        }

        /** Any request the device has to answer: its status. */
        private void checkPresent() throws IOException {
            if (connection.controlTransfer(0x80, 0, 0, 0, new byte[2], 2, 1000) < 0) {
                throw new IOException("the reader was disconnected");
            }
        }

        @Override
        public void write(byte[] data) throws IOException {
            int at = 0;
            while (at < data.length) {
                int n = connection.bulkTransfer(out, data, at, Math.min(16384, data.length - at), WRITE_TIMEOUT_MS);
                if (n <= 0) throw new IOException("the reader stopped listening");
                at += n;
            }
        }

        @Override
        public void setLines(boolean dtr, boolean rts) throws IOException {
            int lines = (dtr ? 1 : 0) | (rts ? 2 : 0);
            if (connection.controlTransfer(0x21, 0x22, lines, control, null, 0, 1000) < 0) {
                throw new IOException("the reader was disconnected");
            }
        }

        @Override
        public void close() {
            connection.close();
        }
    }
}
