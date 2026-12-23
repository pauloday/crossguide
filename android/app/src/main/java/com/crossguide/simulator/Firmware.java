package com.crossguide.simulator;

import java.io.IOException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/** What a firmware file holds, and where it goes in the reader's flash (partitions.csv). */
final class Firmware {
    static final class Part {
        final int address;
        final byte[] data;

        Part(int address, byte[] data) {
            this.address = address;
            this.data = data;
        }
    }

    private static final int BOOTLOADER = 0x2000;
    private static final int PARTITIONS = 0x8000;
    private static final int SETTINGS = 0x9000;
    private static final int BOOT_CHOICE = 0xE000;
    private static final int APP = 0x10000;
    private static final int APP_SIZE = 0x640000;
    private static final int FLASH_SIZE = 0x1000000;

    private Firmware() {}

    /**
     * Takes a full image, which starts at address 0, or the app alone. `full` is a full image to take the boot choice
     * from for an app alone, or the reader could go on starting its second copy; it may be null.
     */
    static List<Part> read(byte[] file, byte[] full) throws IOException {
        List<Part> parts = new ArrayList<>();
        if (isFull(file)) {
            // A blank settings area is no reason to erase the reader's own.
            boolean settings = false;
            for (int i = SETTINGS; i < BOOT_CHOICE; ++i) settings |= file[i] != (byte) 0xFF;
            if (settings) {
                parts.add(part(file, BOOTLOADER, file.length));
            } else {
                parts.add(part(file, BOOTLOADER, SETTINGS));
                parts.add(part(file, BOOT_CHOICE, file.length));
            }
        } else if (isApp(file, 0) && file.length <= APP_SIZE) {
            if (full != null) parts.add(part(full, BOOT_CHOICE, APP));
            parts.add(new Part(APP, file));
        } else {
            throw new IOException("this file is not firmware for the E-Ink 4 Plus");
        }
        return parts;
    }

    private static Part part(byte[] file, int from, int to) {
        return new Part(from, Arrays.copyOfRange(file, from, to));
    }

    private static boolean isFull(byte[] file) {
        return file.length > APP && file.length <= FLASH_SIZE && isImage(file, BOOTLOADER)
                && file[PARTITIONS] == (byte) 0xAA && file[PARTITIONS + 1] == 0x50 && isApp(file, APP);
    }

    /** An image for this chip. */
    private static boolean isImage(byte[] file, int at) {
        return file.length >= at + 0x24 && file[at] == (byte) 0xE9
                && (file[at + 12] & 0xFF | (file[at + 13] & 0xFF) << 8) == EspFlasher.CHIP_ID;
    }

    /** An app, not a bootloader: its description starts with a fixed number. */
    private static boolean isApp(byte[] file, int at) {
        return isImage(file, at) && file[at + 0x20] == 0x32 && file[at + 0x21] == 0x54
                && file[at + 0x22] == (byte) 0xCD && file[at + 0x23] == (byte) 0xAB;
    }
}
