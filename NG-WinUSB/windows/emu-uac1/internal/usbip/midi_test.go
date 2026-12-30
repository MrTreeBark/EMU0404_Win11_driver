// SPDX-License-Identifier: GPL-3.0-or-later
package usbip

import (
	"bufio"
	"bytes"
	"context"
	"encoding/binary"
	"io"
	"log"
	"net"
	"testing"
	"time"
	"virtualcables/internal/uac1"
)

type fakeMIDI struct{ in, out chan []byte }

func (f fakeMIDI) ReadMIDI(ctx context.Context, b []byte) (int, error) {
	select {
	case <-ctx.Done():
		return 0, ctx.Err()
	case data := <-f.in:
		return copy(b, data), nil
	}
}
func (f fakeMIDI) WriteMIDI(ctx context.Context, b []byte) error {
	select {
	case <-ctx.Done():
		return ctx.Err()
	case f.out <- bytes.Clone(b):
		return nil
	}
}
func TestMIDIDescriptors(t *testing.T) {
	d := uac1.NewMIDI(fakeMIDI{})
	s := NewServer("", []*uac1.Device{d}, log.New(io.Discard, "", 0))
	var buf bytes.Buffer
	if err := s.writeDeviceList(&buf); err != nil {
		t.Fatal(err)
	}
	b := buf.Bytes()
	if len(b) != 332 || !bytes.Equal(b[len(b)-9:], []byte{2, 1, 1, 0, 0, 1, 3, 0, 0}) {
		t.Fatalf("USB/IP list: %d bytes", len(b))
	}
	get := func(v uint16, l uint16) []byte {
		data, status := d.HandleControl(uac1.SetupPacket{RequestType: 128, Request: 6, Value: v, Length: l}, nil)
		if status != 0 {
			t.Fatal("descriptor stall")
		}
		return data
	}
	if len(get(256, 8)) != 8 || !bytes.Equal(get(256, 18)[8:12], []byte{255, 255, 5, 228}) {
		t.Fatal("identity")
	}
	config := get(512, 255)
	if len(config) != 101 || int(binary.LittleEndian.Uint16(config[2:])) != len(config) || config[4] != 2 || int(config[41]) != len(config)-36 {
		t.Fatal("USB/MS lengths")
	}
	var blocks [][]byte
	for i := 0; i < len(config); {
		n := int(config[i])
		if n < 2 || n > len(config)-i {
			t.Fatal("length")
		}
		blocks = append(blocks, config[i:i+n])
		i += n
	}
	if len(blocks) != 13 || blocks[3][6] != 3 || blocks[9][2] != 1 || blocks[11][2] != 129 || blocks[10][4] != 1 || blocks[12][4] != 3 || blocks[7][6] != 2 || blocks[8][6] != 1 {
		t.Fatal("jack mapping")
	}
	if _, err := d.HandleControl(uac1.SetupPacket{RequestType: 1, Request: 11, Index: 1, Value: 1}, nil); err == 0 {
		t.Fatal("invalid alt")
	}
	if _, err := d.HandleControl(uac1.SetupPacket{Request: 9, Value: 2}, nil); err == 0 {
		t.Fatal("invalid config")
	}
}
func TestMIDIBulkDuplexAndCancel(t *testing.T) {
	// net.Pipe is in-memory only, with no socket, audio DLL or physical I/O.
	a, b := net.Pipe()
	defer a.Close()
	a.SetDeadline(time.Now().Add(4 * time.Second))
	fake := fakeMIDI{make(chan []byte, 8), make(chan []byte, 8)}
	d := uac1.NewMIDI(fake)
	s := NewServer("", []*uac1.Device{d}, log.New(io.Discard, "", 0))
	stopped := make(chan struct{})
	go func() {
		defer close(stopped)
		defer b.Close()
		s.handleURBs(context.Background(), bufio.NewReader(b), b, d)
	}()
	order := binary.BigEndian
	submit := func(id, dir, n uint32, events []byte) {
		req := SubmitRequest{Basic: BasicHeader{Command: CmdSubmit, Sequence: id, Direction: dir, Endpoint: 1}, TransferBufferLength: n, NumberOfPackets: NoIsoPackets}
		if err := binary.Write(a, order, req); err != nil {
			t.Fatal(err)
		}
		if len(events) > 0 {
			if err := writeAll(a, events); err != nil {
				t.Fatal(err)
			}
		}
	}
	reply := func(kind, id uint32, status int32, n uint32, want []byte) {
		var h [48]byte
		if _, err := io.ReadFull(a, h[:]); err != nil {
			t.Fatal(err)
		}
		if order.Uint32(h[:]) != kind || order.Uint32(h[4:]) != id || int32(order.Uint32(h[20:])) != status || order.Uint32(h[24:]) != n {
			t.Fatalf("unexpected reply %x", h)
		}
		if want != nil {
			data := make([]byte, n)
			if _, err := io.ReadFull(a, data); err != nil || !bytes.Equal(data, want) {
				t.Fatalf("data %x, %v", data, err)
			}
		}
	}
	submit(1, 1, 64, nil)
	reply(RetSubmit, 1, StatusPipe, 0, nil)
	config := SubmitRequest{Basic: BasicHeader{Command: CmdSubmit, Sequence: 2}, Setup: [8]byte{0, 9, 1}}
	if err := binary.Write(a, order, config); err != nil {
		t.Fatal(err)
	}
	reply(RetSubmit, 2, 0, 0, nil)
	submit(3, 1, 64, nil)
	submit(4, 1, 64, nil)
	events := []byte{4, 240, 125, 1, 15, 248, 0, 0, 7, 2, 3, 247, 11, 176, 7, 100, 14, 224, 0, 64}
	submit(5, 0, uint32(len(events)), events)
	reply(RetSubmit, 5, 0, uint32(len(events)), nil)
	if !bytes.Equal(<-fake.out, events) {
		t.Fatal("output altered")
	}
	var unlink [48]byte
	order.PutUint32(unlink[:], CmdUnlink)
	order.PutUint32(unlink[4:], 6)
	order.PutUint32(unlink[20:], 3)
	if err := writeAll(a, unlink[:]); err != nil {
		t.Fatal(err)
	}
	reply(RetUnlink, 6, StatusConnReset, 0, nil)
	fake.in <- []byte{0x19, 0x93, 0, 1, 0, 0, 0, 0}
	fake.in <- events
	reply(RetSubmit, 4, 0, uint32(len(events)), events)
	submit(7, 0, 4, []byte{25, 0x91, 2, 3})
	reply(RetSubmit, 7, StatusPipe, 0, nil)
	submit(8, 0, 3, []byte{9, 0x90, 1})
	reply(RetSubmit, 8, StatusPipe, 0, nil)
	submit(9, 1, 64, nil)
	submit(10, 1, 64, nil)
	fake.in <- []byte{12, 192, 42, 255}
	fake.in <- []byte{15, 250, 0, 0}
	reply(RetSubmit, 9, 0, 4, []byte{12, 192, 42, 0})
	reply(RetSubmit, 10, 0, 4, []byte{15, 250, 0, 0})
	if len(fake.out) != 0 {
		t.Fatal("invalid output accepted")
	}
	submit(11, 1, 64, nil)
	a.Close()
	select {
	case <-stopped:
	case <-time.After(time.Second):
		t.Fatal("shutdown blocked by read")
	}
}
