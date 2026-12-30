// Local experimental UAC1 front end for the 0404. No physical VID or PID.
package uac1

import (
	"context"
	"encoding/binary"
	"math"
	"time"
	"virtualcables/internal/audio"
)

const PacketBytes = 48 * 2 * 3

func New0404() (*Device, error) {
	d, err := NewDevice(4, 32)
	if err != nil {
		return nil, err
	}
	desc := d.Descriptors
	desc.Product = "E-MU 0404 NG"
	desc.Serial = "EMU0404NG-LOCAL-01"
	desc.Strings[1] = stringDescriptor("NG WinUSB local bridge")
	desc.Strings[2] = stringDescriptor(desc.Product)
	desc.Strings[3] = stringDescriptor(desc.Serial)
	desc.Strings[4] = stringDescriptor("E-MU 0404 Out 1-2")
	desc.Strings[5] = stringDescriptor("E-MU 0404 In A-B")
	binary.LittleEndian.PutUint16(desc.Device[10:], 0xe404)
	for pos := 0; pos < len(desc.Config); {
		row := desc.Config[pos : pos+int(desc.Config[pos])]
		switch row[1] {
		case DescriptorCSInterface:
			if len(row) == 11 && row[2] == 2 {
				row[5], row[6] = 3, 24
			}
			if len(row) == 9 && row[2] == 3 && row[3] == 3 {
				row[8] = 4
			}
			if len(row) == 12 && row[2] == 2 && row[3] == 4 {
				row[11] = 5
			}
		case DescriptorEndpoint:
			binary.LittleEndian.PutUint16(row[4:], PacketBytes)
		}
		pos += len(row)
	}
	d.Buffer = audio.NewRing(64 * PacketBytes)
	d.input = audio.NewRing(64 * PacketBytes)
	return d, desc.Validate()
}

// UAC master volume for packed signed 24-bit little-endian PCM. Caller holds mu.
func (d *Device) applyLevel(p []byte, side int) {
	if d.mute[side] {
		clear(p)
		return
	}
	if d.volume[side] == 0 {
		return
	}
	factor := math.Pow(10, float64(d.volume[side])/(20*256))
	for i := 0; i < len(p); i += 3 {
		x := int32(p[i]) | int32(p[i+1])<<8 | int32(int8(p[i+2]))<<16
		y := int32(math.Round(float64(x) * factor))
		p[i], p[i+1], p[i+2] = byte(y), byte(y>>8), byte(y>>16)
	}
}

// ASIO transport boundary, packed stereo. Inactive streams always stay silent.
func (d *Device) Exchange(fromHardware, toHardware []byte) (int, int) {
	d.mu.Lock()
	defer d.mu.Unlock()
	clear(toHardware)
	if d.input == nil || len(fromHardware)%6 != 0 || len(toHardware)%6 != 0 {
		return 0, 0
	}
	in, out := 0, 0
	if d.altSetting[2] == 1 {
		in = d.input.Write(fromHardware)
	}
	if d.altSetting[1] == 1 {
		if d.tick == nil || d.playing || d.Buffer.Available() >= 22*PacketBytes {
			d.playing = true
			out = d.Buffer.ReadSilence(toHardware)
			d.gap += uint64(len(toHardware)-out) / 6
			d.applyLevel(toHardware, 0)
		}
	}
	if d.tick != nil {
		close(d.tick)
		d.tick = make(chan struct{})
	}
	return in, out
}

// Each ASIO tick advances the device by 128 actual frames. Use that clock
// for both endpoints. A stopped clock falls back to nominal USB deadlines.
func (d *Device) Clock(on bool) {
	d.mu.Lock()
	defer d.mu.Unlock()
	if d.tick != nil {
		close(d.tick)
		d.tick = nil
	}
	d.Buffer.Reset()
	d.input.Reset()
	d.playing = false
	d.gap = 0
	if on {
		d.tick = make(chan struct{})
	}
}
func (d *Device) Pace(ctx context.Context, ep uint32, size int) bool {
	if d.input == nil || size <= 0 || size > 24*PacketBytes {
		return false
	}
	var timer *time.Timer
	defer func() {
		if timer != nil {
			timer.Stop()
		}
	}()
	for {
		d.mu.Lock()
		tick := d.tick
		active := tick != nil && d.altSetting[uint8(ep)] == 1
		queued := d.Buffer.Available()
		ready := (ep == 1 && ((!d.playing && queued < 22*PacketBytes) || queued+size <= 34*PacketBytes)) ||
			(ep == 2 && d.input.Available() >= size+2*PacketBytes)
		d.mu.Unlock()
		if !active {
			return false
		}
		if ready {
			return true
		}
		if timer == nil {
			timer = time.NewTimer(45 * time.Millisecond)
		}
		select {
		case <-ctx.Done():
			return false
		case <-timer.C:
			return false
		case <-tick:
		}
	}
}
func (d *Device) Totals() (uint64, uint64, uint64, uint64, uint64) {
	d.mu.Lock()
	defer d.mu.Unlock()
	_, inDrop, inStarve := d.input.Stats()
	_, outDrop, outStarve := d.Buffer.Stats()
	return inDrop / 6, inStarve / 6, outDrop / 6, outStarve / 6, d.during
}
