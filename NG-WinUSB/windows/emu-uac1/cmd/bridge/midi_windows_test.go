// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"context"
	"crypto/rand"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"syscall"
	"testing"
	"time"
	"unsafe"
)

func TestMIDIDetachOwnership(t *testing.T) {
	text := "Port 002: virtual (ffff:e404) usbip://127.0.0.1:32404/1-4\nPort 004: MIDI (ffff:e405) usbip://127.0.0.1:32405/1-5\n"
	if !ownsMIDIPort("4", text) {
		t.Fatal("own port")
	}
	for _, p := range []string{"2", "3", "4 ", "?", "", "0004"} {
		if ownsMIDIPort(p, text) {
			t.Fatal("foreign port")
		}
	}
}

// No actual MidiOpen entry point or USB worker exists in this test DLL.
func TestMIDINativeFixture(t *testing.T) {
	base := os.Getenv("EMU_MIDI_FIXTURE")
	if base == "" {
		t.Skip("Set by the native build")
	}
	dll, err := syscall.LoadDLL(filepath.Join(base, "midi_test_link.dll"))
	if err != nil {
		t.Fatal(err)
	}
	defer dll.Release()
	if _, err = dll.FindProc("MidiOpen"); err == nil {
		t.Fatal("not a fixture")
	}
	var random [16]byte
	if _, err = rand.Read(random[:]); err != nil {
		t.Fatal(err)
	}
	token := fmt.Sprintf("%x", random)
	id, _ := syscall.UTF16PtrFromString(token)
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	handle, _, _ := dll.MustFindProc("MidiOpenTest").Call(uintptr(unsafe.Pointer(id)))
	runtime.KeepAlive(id)
	if handle == 0 {
		t.Fatal("test session")
	}
	closeSession := dll.MustFindProc("MidiClose")
	defer func() {
		if handle != 0 {
			closeSession.Call(handle)
		}
	}()
	p := nativeMIDI{handle, dll.MustFindProc("MidiRead"), dll.MustFindProc("MidiWrite")}
	ctx, cancel := context.WithTimeout(context.Background(), 8*time.Second)
	defer cancel()
	mock := exec.CommandContext(ctx, filepath.Join(base, "midi_test.exe"), "--owner", token)
	mock.SysProcAttr = &syscall.SysProcAttr{HideWindow: true}
	if err = mock.Start(); err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- mock.Wait() }()
	b := make([]byte, 512)
	for {
		n, err := p.ReadMIDI(ctx, b)
		if err != nil {
			t.Fatal(err)
		}
		if n == 0 {
			continue
		}
		if n != 8 || b[1] != 0xb0 || b[5] != 0xf8 {
			t.Fatal("MIDI IN")
		}
		break
	}
	for j := 0; j < 512; j += 4 {
		b[j] = 11
		b[j+1] = 176
		b[j+2] = 7
		b[j+3] = byte(j / 4)
	}
	if err = p.WriteMIDI(ctx, b); err != nil {
		t.Fatal(err)
	}
	closeSession.Call(handle)
	handle = 0
	if err = <-done; err != nil {
		t.Fatal(err)
	}
}
