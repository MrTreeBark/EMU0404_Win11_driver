// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"context"
	"errors"
	"fmt"
	"log"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"syscall"
	"time"
	"unsafe"
	"virtualcables/internal/uac1"
	"virtualcables/internal/usbip"
)

const midiPort = "32405"

type nativeMIDI struct {
	handle uintptr
	rx, tx *syscall.Proc
}

var noMIDI = errors.New("MIDI transport unavailable")

func (m nativeMIDI) ReadMIDI(ctx context.Context, b []byte) (int, error) {
	if len(b) == 0 {
		return 0, nil
	}
	if err := ctx.Err(); err != nil {
		return 0, err
	}
	n, _, _ := m.rx.Call(m.handle, uintptr(unsafe.Pointer(&b[0])), uintptr(len(b)))
	runtime.KeepAlive(b)
	if n > uintptr(len(b)) {
		return 0, noMIDI
	}
	return int(n), nil
}
func (m nativeMIDI) WriteMIDI(ctx context.Context, b []byte) error {
	for len(b) > 0 {
		if err := ctx.Err(); err != nil {
			return err
		}
		count := min(len(b), 512)
		result, _, _ := m.tx.Call(m.handle, uintptr(unsafe.Pointer(&b[0])), uintptr(count))
		runtime.KeepAlive(b)
		if result != 1 {
			return noMIDI
		}
		b = b[count:]
	}
	return nil
}
func midiMain(state string, stopOnly bool) error {
	stop := filepath.Join(state, "midi.stop")
	if stopOnly {
		return os.WriteFile(stop, nil, 0600)
	}
	path, err := os.Executable()
	if err != nil {
		return err
	}
	lib, err := syscall.LoadDLL(filepath.Join(filepath.Dir(path), "asio_link.dll"))
	if err != nil {
		return err
	}
	defer lib.Release()
	proc := map[string]*syscall.Proc{}
	for _, name := range []string{"MidiOpen", "MidiRead", "MidiWrite", "MidiClose"} {
		if proc[name], err = lib.FindProc(name); err != nil {
			return err
		}
	}
	// MidiOpen/Close share a Windows mutex. Keep its ownership on one OS thread.
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	handle, _, _ := proc["MidiOpen"].Call()
	if handle == 0 {
		return errors.New("MIDI is already active or unavailable")
	}
	defer proc["MidiClose"].Call(handle)
	if err = os.Remove(stop); err != nil && !errors.Is(err, os.ErrNotExist) {
		return err
	}
	f, err := os.OpenFile(filepath.Join(state, "midi.log"), os.O_CREATE|os.O_APPEND|os.O_WRONLY, 0600)
	if err != nil {
		return err
	}
	defer f.Close()
	info, err := f.Stat()
	if err != nil {
		return err
	}
	log.SetOutput(&cappedLog{f: f, size: info.Size()})
	port := nativeMIDI{handle, proc["MidiRead"], proc["MidiWrite"]}
	for attempt := 0; ; attempt++ {
		if _, err = os.Stat(stop); err == nil {
			return nil
		}
		err = midiSession(port, stop)
		if err == nil {
			return nil
		}
		log.Print(err)
		if errors.Is(err, disconnected) {
			attempt = 0
		} else if attempt >= 5 {
			return err
		}
		time.Sleep(2 * time.Second)
	}
}
func ownsMIDIPort(portNumber, listing string) bool {
	if len(portNumber) == 0 || len(portNumber) > 3 || strings.Trim(portNumber, "0123456789") != "" {
		return false
	}
	for _, entry := range strings.Split(listing, "Port ")[1:] {
		h, _, _ := strings.Cut(entry, ":")
		if strings.TrimLeft(h, "0") == portNumber && strings.Contains(entry, "(ffff:e405)") && strings.Contains(entry, "usbip://127.0.0.1:"+midiPort+"/1-5") {
			return true
		}
	}
	return false
}
func midiSession(port nativeMIDI, stop string) error {
	d := uac1.NewMIDI(port)
	ctx, cancel := context.WithCancel(context.Background())
	s := usbip.NewServer(host+":"+midiPort, []*uac1.Device{d}, log.Default())
	s.Authorize = kernelPeer
	s.Disconnected = cancel
	done := make(chan error, 1)
	go func() { done <- s.Serve(ctx); close(done) }()
	defer func() { cancel(); <-done; s.Join() }()
	select {
	case <-s.Ready():
	case err := <-done:
		return err
	}
	number, err := cli("--tcp-port", midiPort, "attach", "-r", host, "-b", d.BusID, "--once", "--terse")
	if err != nil {
		return fmt.Errorf("MIDI attach %w", err)
	}
	defer func() {
		if listing, err := cli("port"); err == nil && ownsMIDIPort(number, listing) {
			_, _ = cli("detach", "-p", number)
		}
	}()
	tick := time.NewTicker(250 * time.Millisecond)
	defer tick.Stop()
	for {
		select {
		case <-ctx.Done():
			return disconnected
		case <-tick.C:
			if _, err := os.Stat(stop); err == nil {
				return nil
			}
		}
	}
}
