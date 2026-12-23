package com.crossguide.simulator;

import java.io.DataInputStream;
import java.io.IOException;
import java.io.InputStream;

/** Reads the flasher stub as build.sh packs it: entry, then address, length and bytes of its code and of its data. */
final class FlasherStub {
    private FlasherStub() {}

    static EspFlasher.Stub read(InputStream from) throws IOException {
        try (DataInputStream in = new DataInputStream(from)) {
            EspFlasher.Stub stub = new EspFlasher.Stub();
            stub.entry = in.readInt();
            stub.textStart = in.readInt();
            stub.text = new byte[in.readInt()];
            in.readFully(stub.text);
            stub.dataStart = in.readInt();
            stub.data = new byte[in.readInt()];
            in.readFully(stub.data);
            return stub;
        }
    }
}
