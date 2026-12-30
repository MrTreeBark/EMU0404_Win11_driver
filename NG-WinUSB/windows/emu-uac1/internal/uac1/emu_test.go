package uac1

import (
	"bytes"
	"encoding/binary"
	"testing"
)

func TestEMU0404(t *testing.T) {
	d, e := New0404()
	if e != nil {
		t.Fatal(e)
	}
	desc := d.Descriptors
	f, p := 0, 0
	for pos := 0; pos < len(desc.Config); {
		r := desc.Config[pos : pos+int(desc.Config[pos])]
		if len(r) == 11 && r[1] == DescriptorCSInterface && r[2] == 2 {
			if !bytes.Equal(r[4:], []byte{2, 3, 24, 1, 128, 187, 0}) {
				t.Fatal("format")
			}
			f++
		}
		if r[1] == DescriptorEndpoint {
			if binary.LittleEndian.Uint16(r[4:]) != 288 {
				t.Fatal("packet size")
			}
			p++
		}
		pos += len(r)
	}
	if p != 2 || f != 2 {
		t.Fatal("stereo duplex")
	}
	req := func(q SetupPacket, data []byte) {
		if _, rc := d.HandleControl(q, data); rc != 0 {
			t.Fatal(q)
		}
	}
	req(SetupPacket{Request: RequestSetConfiguration, Value: 1}, nil)
	for k := uint16(1); k <= 2; k++ {
		req(SetupPacket{RequestType: 1, Request: RequestSetInterface, Index: k, Value: 1}, nil)
	}
	a := bytes.Repeat([]byte{0, 0, 128, 255, 255, 127}, 48)
	b := bytes.Repeat([]byte{1, 2, 3, 4, 5, 6}, 48)
	out, rec := make([]byte, len(a)), make([]byte, len(b))
	d.WritePlayback(a)
	if d.ReadCapture(rec) != 0 || !bytes.Equal(rec, make([]byte, len(rec))) {
		t.Fatal("playback leaked into capture")
	}
	d.Exchange(b, out)
	d.ReadCapture(rec)
	if !bytes.Equal(a, out) || !bytes.Equal(b, rec) {
		t.Fatal("crossed channels or corrupted PCM")
	}
	req(SetupPacket{RequestType: 0x21, Request: AudioSetCur, Index: 0x0200, Value: 0x0100, Length: 1}, []byte{1})
	d.WritePlayback(a)
	d.Exchange(b, out)
	d.ReadCapture(rec)
	if !bytes.Equal(out, make([]byte, len(out))) || !bytes.Equal(b, rec) {
		t.Fatal("independent mute")
	}
	req(SetupPacket{RequestType: 0x21, Request: AudioSetCur, Index: 0x0500, Value: 0x0200, Length: 2}, int16LE(-6*256))
	d.Exchange(a, out)
	d.ReadCapture(rec)
	if rec[2] != 0xbf || rec[5] != 0x40 {
		t.Fatal("signed 24-bit volume", rec[:6])
	}
	d.Exchange(b, out)
	req(SetupPacket{RequestType: 1, Request: RequestSetInterface, Index: 2, Value: 0}, nil)
	req(SetupPacket{RequestType: 1, Request: RequestSetInterface, Index: 2, Value: 1}, nil)
	if d.ReadCapture(rec) != 0 {
		t.Fatal("stale capture")
	}
	t.Logf("%s | playback + capture | S24LE 48000 Hz | 2 x %d bytes/ms | isolation, levels, reset OK", d.Product(), PacketBytes)
}
