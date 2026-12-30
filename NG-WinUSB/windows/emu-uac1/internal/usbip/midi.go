// SPDX-License-Identifier: GPL-3.0-or-later
package usbip

import (
	"context"
	"virtualcables/internal/uac1"
)

// A pending MIDI IN can wait indefinitely. Never serialize it with output,
// EP0 enumeration or UNLINK. Preserve submission order within each direction.
func (c *connectionState) queueMIDI(parent context.Context, tails map[uint32]chan struct{}, d *uac1.Device, j parsedSubmit) bool {
	r := j.req
	seq, dir := r.Basic.Sequence, r.Basic.Direction
	if r.Basic.Endpoint != 1 || dir > 1 || r.IsIsochronous() || r.TransferBufferLength > 65536 || r.TransferBufferLength%4 != 0 || !d.MIDIConfigured() {
		return c.writeSubmit(r, StatusPipe, 0, nil, nil, 0) == nil
	}
	c.mu.Lock()
	if len(c.pending) >= 128 || c.pending[seq] != nil {
		c.mu.Unlock()
		return false
	}
	ctx, cancel := context.WithCancel(parent)
	c.pending[seq] = cancel
	c.mu.Unlock()
	prev, next := tails[dir], make(chan struct{})
	tails[dir] = next
	c.wg.Add(1)
	go func() {
		defer c.wg.Done()
		defer close(next)
		defer cancel()
		if prev != nil {
			<-prev
		}
		var data []byte
		var err error
		var n int
		if ctx.Err() == nil && r.TransferBufferLength > 0 {
			if dir == DirectionIn {
				b := make([]byte, min(512, int(r.TransferBufferLength)))
				for ctx.Err() == nil {
					n, err = d.MIDI.ReadMIDI(ctx, b)
					if err != nil || n < 0 || n > len(b) || n%4 != 0 {
						n = -1
						break
					}
					n, _ = uac1.MIDIEvents(b[:n], false)
					if n > 0 {
						data = b[:n]
						break
					}
				}
			} else {
				size, ok := uac1.MIDIEvents(j.out, true)
				if !ok {
					n = -1
				} else {
					if size != 0 {
						err = d.MIDI.WriteMIDI(ctx, j.out[:size])
					}
					n = len(j.out)
				}
			}
		}
		c.mu.Lock()
		delete(c.pending, seq)
		cancelled := ctx.Err() != nil
		c.mu.Unlock()
		if cancelled {
			return
		} // only the UNLINK reply is due
		if n < 0 || err != nil {
			_ = c.writeSubmit(r, StatusPipe, 0, nil, nil, 0)
			return
		}
		_ = c.writeSubmit(r, StatusOK, uint32(n), data, nil, 0)
	}()
	return true
}
