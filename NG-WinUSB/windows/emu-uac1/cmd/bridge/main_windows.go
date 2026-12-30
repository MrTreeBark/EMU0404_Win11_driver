// Local E-MU 0404 Windows audio bridge.
package main

import (
	"context"
	"encoding/binary"
	"errors"
	"fmt"
	"log"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"sync"
	"syscall"
	"time"
	"unsafe"
	"virtualcables/internal/uac1"
	"virtualcables/internal/usbip"
)

var usbipExe = filepath.Join(os.Getenv("ProgramFiles"), "USBip", "usbip.exe")

const host = "127.0.0.1"
const port = "32404"

// The USB/IP client opens the connection from the System process (WSK).
// Check both ends of that exact IPv4 connection before accepting any bytes.
func kernelPeer(c net.Conn) bool {
	peer, local := c.RemoteAddr().(*net.TCPAddr), c.LocalAddr().(*net.TCPAddr)
	if !peer.IP.Equal(net.IPv4(127, 0, 0, 1)) {
		return false
	}
	api := syscall.NewLazyDLL(filepath.Join(os.Getenv("SystemRoot"), "System32", "iphlpapi.dll")).NewProc("GetExtendedTcpTable")
	b := make([]byte, 1024*1024)
	n := uint32(len(b))
	rc, _, _ := api.Call(uintptr(unsafe.Pointer(&b[0])), uintptr(unsafe.Pointer(&n)), 0, 2, 5, 0)
	if rc != 0 {
		log.Printf("TCP query failed %d", rc)
		return false
	}
	le, be := binary.LittleEndian, binary.BigEndian
	for rows, r := le.Uint32(b), b[4:]; rows > 0 && len(r) >= 24; rows, r = rows-1, r[24:] {
		if le.Uint32(r) == 5 && le.Uint32(r[4:]) == 0x0100007f && le.Uint32(r[12:]) == 0x0100007f && int(be.Uint16(r[8:])) == peer.Port && int(be.Uint16(r[16:])) == local.Port {
			pid := le.Uint32(r[20:])
			log.Printf("loopback TCP client PID=%d", pid)
			return pid == 4
		}
	}
	log.Print("No matching System connection")
	return false
}

func cli(args ...string) (string, error) {
	ctx, cancel := context.WithTimeout(context.Background(), 12*time.Second)
	defer cancel()
	cmd := exec.CommandContext(ctx, usbipExe, args...)
	cmd.SysProcAttr = &syscall.SysProcAttr{HideWindow: true}
	out, err := cmd.CombinedOutput()
	return strings.TrimSpace(string(out)), err
}

func main() {
	log.SetFlags(log.LstdFlags | log.Lmicroseconds)
	if err := run(); err != nil {
		log.Fatal(err)
	}
}

type cappedLog struct {
	sync.Mutex
	f    *os.File
	size int64
}

func (c *cappedLog) Write(p []byte) (int, error) {
	c.Lock()
	defer c.Unlock()
	if c.size >= 1024*1024 {
		if err := c.f.Truncate(0); err != nil {
			return 0, err
		}
		c.size = 0
	}
	n, err := c.f.Write(p)
	c.size += int64(n)
	return n, err
}

var disconnected = errors.New("USB/IP session lost")

func run() error {
	root, err := os.UserCacheDir()
	if err != nil {
		return err
	}
	state := filepath.Join(root, "EMU0404NG")
	if err = os.MkdirAll(state, 0700); err != nil {
		return err
	}
	if len(os.Args) == 2 && (os.Args[1] == "--midi" || os.Args[1] == "--stop-midi") {
		return midiMain(state, os.Args[1] == "--stop-midi")
	}
	stop := filepath.Join(state, "stop")
	if len(os.Args) == 2 && os.Args[1] == "--stop" {
		return os.WriteFile(stop, nil, 0600)
	}
	if len(os.Args) > 1 && os.Args[1] == "--background" {
		f, err := os.OpenFile(filepath.Join(state, "bridge.log"), os.O_CREATE|os.O_APPEND|os.O_WRONLY, 0600)
		if err != nil {
			return err
		}
		info, err := f.Stat()
		if err != nil {
			return err
		}
		log.SetOutput(&cappedLog{f: f, size: info.Size()})
	}
	for attempt := 0; ; attempt++ {
		if attempt > 0 {
			time.Sleep(2 * time.Second)
			if _, err := os.Stat(stop); err == nil {
				return nil
			}
		}
		err := session(stop)
		if errors.Is(err, disconnected) {
			log.Print(err)
			attempt = 0
			continue
		}
		var cliError *exec.ExitError
		if errors.As(err, &cliError) && attempt < 6 {
			log.Print(err)
			continue
		}
		return err
	}
}
func session(stop string) error {
	d, err := uac1.New0404()
	if err != nil {
		return err
	}
	var measure func()
	if len(os.Args) == 2 && os.Args[1] == "--measure" {
		path, err := os.Executable()
		if err != nil {
			return err
		}
		lib, err := syscall.LoadDLL(filepath.Join(filepath.Dir(path), "asio_link.dll"))
		if err != nil {
			return err
		}
		defer lib.Release()
		trace, err := lib.FindProc("MarkCapture")
		if err != nil {
			return fmt.Errorf("diagnostic DLL required: %w", err)
		}
		probe, err := lib.FindProc("Measure0404")
		if err != nil {
			return fmt.Errorf("diagnostic DLL required: %w", err)
		}
		d.TraceCapture = func(p []byte) {
			if len(p) > 0 {
				trace.Call(uintptr(unsafe.Pointer(&p[0])), uintptr(len(p)))
			}
		}
		measure = func() {
			var b [2048]byte
			rc, _, _ := probe.Call(uintptr(unsafe.Pointer(&b[0])), uintptr(len(b)))
			log.Printf("MEASURE rc=%d %s", rc, strings.TrimRight(string(b[:]), "\x00"))
		}
	}
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	wake := make(chan chan struct{}, 1)
	d.Wake = func() {
		ok := make(chan struct{})
		select {
		case wake <- ok:
		case <-ctx.Done():
			return
		}
		select {
		case <-ok:
		case <-ctx.Done():
		case <-time.After(700 * time.Millisecond):
			log.Print("Startup timeout")
		}
	}
	s := usbip.NewServer(host+":"+port, []*uac1.Device{d}, log.Default())
	s.Authorize = kernelPeer
	s.Disconnected = cancel
	done := make(chan error, 1)
	go func() { done <- s.Serve(ctx) }()
	select {
	case <-s.Ready():
	case err := <-done:
		return err
	}
	if err = os.Remove(stop); err != nil && !os.IsNotExist(err) {
		return err
	}
	output, err := cli("--tcp-port", port, "attach", "-r", host, "-b", d.BusID, "--once", "--terse")
	if err != nil {
		return fmt.Errorf("attach %w %q", err, output)
	}
	log.Printf("Port %q attached", output)
	defer func() {
		mapping, _ := cli("port")
		if len(output) <= 3 && len(output) > 0 && strings.Trim(output, "0123456789") == "" {
			for _, entry := range strings.Split(mapping, "Port ")[1:] {
				h, _, _ := strings.Cut(entry, ":")
				if strings.TrimLeft(h, "0") == output && strings.Contains(entry, "(ffff:e404)") && strings.Contains(entry, "usbip://127.0.0.1:32404/1-4") {
					msg, derr := cli("detach", "-p", output)
					log.Printf("detach %s %v", msg, derr)
				}
			}
		}
	}()
	if measure != nil {
		complete := make(chan struct{})
		go func() { defer close(complete); time.Sleep(1200 * time.Millisecond); measure() }()
		defer func() { <-complete }()
	}
	if err := engine(ctx, d, stop, wake); err != nil {
		return err
	}
	if ctx.Err() != nil {
		return disconnected
	}
	return nil
}
