package main

import (
	"context"
	"fmt"
	"log"
	"os"
	"path/filepath"
	"runtime"
	"syscall"
	"time"
	"unsafe"
	"virtualcables/internal/uac1"
)

func engine(ctx context.Context, d *uac1.Device, stop string, wake <-chan chan struct{}) error {
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	exe, err := os.Executable()
	if err != nil {
		return err
	}
	lib, err := syscall.LoadDLL(filepath.Join(filepath.Dir(exe), "asio_link.dll"))
	if err != nil {
		return err
	}
	release := true
	defer func() {
		if release {
			lib.Release()
		}
	}()
	start, pull, push, finish := lib.MustFindProc("Start0404"), lib.MustFindProc("Pull0404"), lib.MustFindProc("Push0404"), lib.MustFindProc("Stop0404")
	var input, output, silence, discarded [128 * 6]byte
	var padded, totalPadded int
	var active bool
	var idle, next, last, check time.Time
	var skipped uint64
	var verify uintptr
	if len(os.Args) == 2 && os.Args[1] == "--verify-render" {
		verify = 1
		log.Print("TEST mode: hardware forced silent")
	}
	closeSession := func() error {
		if !active {
			return nil
		}
		active = false
		d.Clock(false)
		var s [12]uint64
		status, _, _ := finish.Call(uintptr(unsafe.Pointer(&s[0])))
		if verify != 0 {
			log.Printf("marker frames L=+3 R=-7 matched=%d unexpected=%d", s[10], s[11])
		}
		a, b, c, e, gaps := d.Totals()
		log.Printf("Windows clock fallback frames=%d (silence during callback gaps)", totalPadded*128)
		log.Printf("UAC cumulative output gaps between packets=%d frames, silence after final packet=%d frames", gaps, e-gaps)
		log.Printf("ASIO stop rc=%d blocks=%d rate=%d restored=%d missing=%d overrun=%d loss_pkt=%d loss_frames=%d nonzeroOut=%d nativeDrop=%d nativeStarve=%d skipped=%d; UAC cumulative inputDrop=%d inputStarve=%d outputDrop=%d outputStarve=%d", status, s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7], s[8], s[9], skipped, a, b, c, e)
		clear(input[:])
		clear(output[:])
		if status == 3 {
			log.Print("Hardware unavailable, will retry if still requested")
			return nil
		}
		if status != 0 {
			release = false
			return fmt.Errorf("ASIO shutdown %d", status)
		}
		return nil
	}
	defer closeSession()
	for {
		now := time.Now()
		if now.After(check) {
			if _, err := os.Stat(stop); err == nil || ctx.Err() != nil {
				return nil
			}
			check = now.Add(200 * time.Millisecond)
		}
		var ack chan struct{}
		if active {
			select {
			case ack = <-wake:
			default:
			}
		} else {
			select {
			case ack = <-wake:
			case <-time.After(100 * time.Millisecond):
			case <-ctx.Done():
				return nil
			}
		}
		playing, capturing := d.PlaybackActive(), d.CaptureActive()
		if playing || capturing {
			idle = time.Time{}
			if !active && time.Now().After(next) {
				before := time.Now()
				status, _, _ := start.Call(verify)
				log.Printf("ASIO start rc=%d playback=%t capture=%t took=%s", status, playing, capturing, time.Since(before))
				if status == 0 {
					active = true
					padded, totalPadded = 0, 0
					skipped = 0
					last = time.Now()
					d.Clock(true)
				} else {
					next = time.Now().Add(2 * time.Second)
				}
			}
		} else if active {
			if idle.IsZero() {
				idle = now
			} else if now.Sub(idle) > 450*time.Millisecond {
				if err := closeSession(); err != nil {
					return err
				}
			}
		}
		if ack != nil {
			close(ack)
		}
		if !active {
			continue
		}
		n, _, _ := pull.Call(uintptr(unsafe.Pointer(&input[0])))
		if n != uintptr(len(input)) {
			age := time.Since(last)
			if age > 350*time.Millisecond {
				log.Print("No callbacks, closing device")
				if err := closeSession(); err != nil {
					return err
				}
				next = time.Now().Add(2 * time.Second)
			} else if age >= 10*time.Millisecond {
				// During a 48 kHz ASIO handoff there is no real capture.
				// Keep USB/IP on time, consume Windows output in real time
				// and never queue stale audio for the returning device.
				target := int(age * 48000 / (time.Second * 128))
				for padded < target {
					d.Exchange(silence[:], discarded[:])
					padded++
					totalPadded++
				}
				clear(discarded[:])
			}
			continue
		}
		padded = 0
		last = time.Now()
		d.Exchange(input[:], output[:])
		n, _, _ = push.Call(uintptr(unsafe.Pointer(&output[0])))
		if n == 0 {
			skipped++
		}
		runtime.KeepAlive(&input)
		runtime.KeepAlive(&output)
	}
}
