// SPDX-License-Identifier: GPL-3.0-or-later
package uac1

import (
	"context"
	"encoding/binary"
)

// The 0404 vendor interface already speaks USB-MIDI 1.0, cable 0. Keep
// four-byte events intact in both directions, including interleaved realtime.
type MIDIPort interface {
	ReadMIDI(context.Context, []byte) (int, error)
	WriteMIDI(context.Context, []byte) error
}

func NewMIDI(port MIDIPort) *Device {
	const name = "E-MU 0404 MIDI"
	d := &Descriptors{Product: name, Serial: "EMU0404NG-MIDI", CableNumber: 5,
		Device: []byte{18, 1, 0x10, 1, 0, 0, 0, 64, 0xff, 0xff, 0x05, 0xe4, 0, 1, 1, 2, 3, 1},
		Config: []byte{
			9, 2, 0, 0, 2, 1, 0, 0x80, 50,
			9, 4, 0, 0, 0, 1, 1, 0, 0, // AC with a single MIDIStreaming interface
			9, 0x24, 1, 0, 1, 9, 0, 1, 1,
			9, 4, 1, 0, 2, 1, 3, 0, 0,
			7, 0x24, 1, 0, 1, 65, 0, // MS header through final CS endpoint
			6, 0x24, 2, 1, 1, 0, // embedded IN
			6, 0x24, 2, 2, 2, 0, // external IN
			9, 0x24, 3, 1, 3, 1, 2, 1, 0, // embedded OUT from external IN
			9, 0x24, 3, 2, 4, 1, 1, 1, 0, // external OUT from embedded IN
			9, 5, 1, 2, 64, 0, 0, 0, 0, 5, 0x25, 1, 1, 1,
			9, 5, 0x81, 2, 64, 0, 0, 0, 0, 5, 0x25, 1, 1, 3,
		},
	}
	binary.LittleEndian.PutUint16(d.Config[2:], uint16(len(d.Config)))
	d.Strings = map[uint8][]byte{0: {4, 3, 9, 4}, 1: stringDescriptor("0404 NG"), 2: stringDescriptor(d.Product), 3: stringDescriptor(d.Serial)}
	return &Device{Number: 5, BusID: "1-5", Descriptors: d, MIDI: port}
}

func (d *Device) midiControl(p SetupPacket) ([]byte, int32) {
	switch p.Request {
	case RequestGetDescriptor:
		if p.RequestType == 0x80 {
			if b, ok := d.Descriptors.GetDescriptor(uint8(p.Value>>8), uint8(p.Value)); ok {
				return truncate(b, p.Length), 0
			}
		}
	case RequestSetAddress:
		if p.RequestType == 0 && p.Value < 128 {
			return nil, 0
		}
	case RequestSetConfiguration:
		if p.RequestType == 0 && p.Value <= 1 {
			d.configuration = byte(p.Value)
			return nil, 0
		}
	case RequestGetConfiguration:
		if p.RequestType == 0x80 {
			return truncate([]byte{d.configuration}, p.Length), 0
		}
	case RequestSetInterface:
		if p.RequestType == 1 && p.Index < 2 && p.Value == 0 {
			return nil, 0
		}
	case RequestGetInterface:
		if p.RequestType == 0x81 && p.Index < 2 {
			return truncate([]byte{0}, p.Length), 0
		}
	case RequestGetStatus:
		if p.RequestType == 0x80 || p.RequestType == 0x81 && p.Index < 2 || p.RequestType == 0x82 && (p.Index == 1 || p.Index == 0x81 || p.Index == 0) {
			return truncate([]byte{0, 0}, p.Length), 0
		}
	case RequestClearFeature:
		if p.RequestType == 2 && p.Value == 0 && (p.Index == 1 || p.Index == 0x81) {
			return nil, 0
		}
	}
	return nil, -32
}

// Validate and compact in-place. Ignore zero-filled USB padding. Never
// remap another cable or forward reserved CINs onto the physical output.
func MIDIEvents(b []byte, strict bool) (int, bool) {
	if len(b)%4 != 0 {
		return 0, false
	}
	n := 0
	for i := 0; i < len(b); i += 4 {
		e := b[i : i+4]
		if binary.LittleEndian.Uint32(e) == 0 {
			continue
		}
		cin := e[0]
		if cin < 2 || cin > 15 || (cin >= 8 && cin <= 14 && cin != e[1]>>4) {
			if strict {
				return 0, false
			}
			continue
		}
		size := [16]int{0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1}[cin]
		copy(b[n:n+4], e)
		clear(b[n+1+size : n+4])
		n += 4
	}
	return n, true
}

func (d *Device) MIDIConfigured() bool {
	d.mu.Lock()
	defer d.mu.Unlock()
	return d.configuration == 1
}
