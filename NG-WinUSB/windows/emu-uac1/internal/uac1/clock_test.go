package uac1

import (
	"bytes"
	"context"
	"testing"
)

func TestHardwarePacing(t *testing.T) {
	d, err := New0404()
	if err != nil {
		t.Fatal(err)
	}
	d.HandleControl(SetupPacket{Request: RequestSetConfiguration, Value: 1}, nil)
	for i := uint16(1); i <= 2; i++ {
		d.HandleControl(SetupPacket{RequestType: 1, Request: RequestSetInterface, Index: i, Value: 1}, nil)
	}
	d.Clock(true)
	// A canceled context polls readiness without waiting for a real clock.
	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	usb := bytes.Repeat([]byte{1, 0, 0, 2, 0, 0}, 480)
	mic := bytes.Repeat([]byte{3, 0, 0, 4, 0, 0}, 128)
	out := make([]byte, len(mic))
	rec := make([]byte, len(usb))
	if d.Pace(ctx, 2, len(rec)) {
		t.Fatal("capture ran ahead of the converter")
	}
	for n := 0; n < 3; n++ {
		if !d.Pace(ctx, 1, len(usb)) {
			t.Fatal("failed priming")
		}
		d.WritePlayback(usb)
	}
	if d.Pace(ctx, 1, len(usb)) {
		t.Fatal("playback ran ahead of the converter")
	}
	for n := 0; n < 7500; n++ {
		if d.Pace(ctx, 1, len(usb)) {
			d.WritePlayback(usb)
		}
		d.Exchange(mic, out)
		if !bytes.Equal(out, usb[:len(mic)]) {
			t.Fatal("bad playback", n)
		}
		if d.Pace(ctx, 2, len(rec)) {
			d.ReadCapture(rec)
			if !bytes.Equal(rec, bytes.Repeat(mic, 4)[:len(rec)]) {
				t.Fatal("bad capture", n)
			}
		}
	}
	if a, b, c, e, g := d.Totals(); a|b|c|e|g != 0 {
		t.Fatal("unexpected xruns", a, b, c, e, g)
	}
	d.Clock(false)
	if d.Buffer.Available() != 0 || d.input.Available() != 0 {
		t.Fatal("residual PCM")
	}
}
