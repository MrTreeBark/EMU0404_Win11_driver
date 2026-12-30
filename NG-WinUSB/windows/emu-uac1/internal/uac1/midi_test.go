// SPDX-License-Identifier: GPL-3.0-or-later
package uac1

import (
	"bytes"
	"testing"
)

func TestMIDIEventFraming(t *testing.T) {
	// Exercise transport boundaries, including SysEx fragments, realtime,
	// program change and controller data. No musical material is used.
	valid := [][]byte{
		{2, 0xf1, 1, 0}, {3, 0xf2, 1, 2}, {4, 0xf0, 0x7d, 0x01}, {5, 0xf7, 0, 0},
		{6, 2, 0xf7, 0}, {7, 3, 4, 0xf7}, {11, 0xbf, 7, 0}, {12, 0xc0, 5, 0},
		{13, 0xd1, 127, 0}, {14, 0xe2, 0, 64}, {15, 0xf8, 0, 0},
	}
	var input, want []byte
	for i := 0; i < 2048; i++ {
		e := valid[i%len(valid)]
		input = append(input, 0, 0, 0, 0)
		input = append(input, e...)
		want = append(want, e...)
	}
	n, ok := MIDIEvents(input, true)
	if !ok || n != len(want) || !bytes.Equal(input[:n], want) {
		t.Fatal("multi-packet framing")
	}
	for _, bad := range [][]byte{{1, 0x90, 1, 2}, {15, 1, 2}, {0x1f, 0xf8, 0, 0}, {11, 0xc0, 1, 0}} {
		if _, ok := MIDIEvents(bad, true); ok {
			t.Fatalf("invalid event %x", bad)
		}
	}
	for channel := 0; channel < 16; channel++ {
		b := []byte{11, byte(176 + channel), 1, 0}
		if n, ok := MIDIEvents(b, true); !ok || n != 4 || b[1] != byte(176+channel) {
			t.Fatal("changed channel")
		}
	}
}
