# SPDX-License-Identifier: GPL-3.0-or-later
"""Build a local variant of AudioNG d9bb627c. Never write into the checkout."""
import hashlib
from pathlib import Path
import sys

repo = Path(__file__).resolve().parents[2] / "sources/AudioNG"
dst = Path(sys.argv[1])
dst.mkdir(parents=True, exist_ok=True)

def checked(rel, digest):
    raw = (repo / rel).read_bytes()
    if hashlib.sha256(raw).hexdigest().upper() != digest:
        raise ValueError(f"{rel}: review upstream revision and line endings before porting")
    return raw.decode("utf-8").replace("\r\n", "\n")

checked("windows/asio/emusbk_asio.h", "1E157A7D7A0A01C41EA37FE89146369006240823A22CBDA6CB987C27010D1FC5")
src = checked("windows/asio/emusbk_asio.cpp", "845E8C2F541460ED06AD8A44BA8332585409143E6D9F7F75AB3B359FB1586BCA")
engine = checked("engine/emusbk_engine.c","BB00F68CBCF9226C3CE3DB0C358F399DEA7E5F3B3D66D277007FDB7D28028042")
clock = "// Modified 2026-12-30 for NG WinUSB. Packet clock only.\n" + engine.split("// URB slot types", 1)[0]
if "static void EpStateHandleFb" not in clock or "EmuTransportOpen(" in clock:
    raise ValueError("Invalid NG clock section")
(dst / "ng_clock.inc").write_text(clock, encoding="utf-8")

def lines(first, last):
    return "".join(src.splitlines(keepends=True)[first-1:last])

def method(name):
    start = src.index("EmuAsioDriver::" + name + "(")
    return src[src.rindex("\n",0,start)+1:src.index("\n}",start)+2] + "\n"

def change(text, old, new):
    if text.count(old) != 1:
        raise ValueError(old)
    return text.replace(old, new)

# Keep the physical driver's buffer management, packing, time and channel ABI.
# The shared-memory hub, HKCU preferences, panel, watchers and SYS are not part
# of this build. The WinUSB session implements the opaque EmusbkEngine handle.
core = lines(1,3) + "// Modified 2026-12-30 for 0404 WinUSB. See asio/prepare.py.\n"
core += lines(171,234) + """
    (void)instance_id;
    m_pid = 0x3f04;
    m_auto_sync_spdif = false;
    m_settings_subkey[0] = 0;
    ++objects;
}
"""
for name in ("AddRef", "Release", "FireBufferSwitch", "EngineOutCallback",
             "EngineInCallback", "getChannels", "getSamplePosition"):
    core += method(name)
# 32-bit hosts also query position from threads other than the audio thread.
core = core.replace("LONG64 spos = m_sample_position;",
                    """LONG64 spos =
#ifdef _WIN64
        m_sample_position;
#else
        InterlockedCompareExchange64(&m_sample_position, 0, 0);
#endif""")
core += lines(2079,2135)
core = change(core, "    AggregateDropouts();", "")
# Clock switches even when ASIO opens only input channels. Empty OUT slots
# are already zeroed and missing channel pointers are handled by NG.
core = change(core, "n_outs <= 0 || !self->m_buffer_infos", "!self->m_buffer_infos")
core = change(core, "    const long n_outs    = self->m_num_outputs;", "")
# Atomically publish the exact start of the ASIO block even if a 1 ms packet
# straddles the boundary. The first call is at position 0, after a silent block.
core = change(core, "    InterlockedAdd64(&self->m_sample_position, (LONG64)frames);", "")
core = change(core, "            self->FireBufferSwitch();",
              """            if (self->m_eng_out->stats.switches++)
                InterlockedAdd64(&self->m_sample_position, buf_size);
            self->FireBufferSwitch();""")
core = change(core, "    info->isActive     = m_buffers_created ? ASIOTrue : ASIOFalse;",
"""    if (info->channel < 0 || info->channel >= 2) return ASE_InvalidParameter;
    auto active = info->isInput ? m_input_infos : m_output_infos;
    info->isActive = (active && active[info->channel]) ? ASIOTrue : ASIOFalse;""")

core += lines(2136,2137) + """
    if (!m_initialized || m_buffers_created) return ASE_InvalidMode;
    if (!bufferInfos || !callbacks || !callbacks->bufferSwitch ||
        numChannels < 1 || numChannels > 4 || bufferSize < 128 ||
        bufferSize > 1024 || (bufferSize & (bufferSize - 1))) return ASE_InvalidParameter;
    bool seen[2][2] = {};
    for(long i = 0; i < numChannels; ++i) {
        const auto &b = bufferInfos[i];
        if (b.channelNum < 0 || b.channelNum >= 2 || seen[!!b.isInput][b.channelNum])
            return ASE_InvalidParameter;
        seen[!!b.isInput][b.channelNum] = true;
    }
""" + lines(2211,2330) + lines(2350,2368) + """
    if (n_in && !m_fifo_capacity) {
        disposeBuffers();
        for(long i=0; i<numChannels; ++i) bufferInfos[i].buffers[0]=bufferInfos[i].buffers[1]=nullptr;
        return ASE_NoMemory;
    }
    return ASE_OK;
}
"""
core += lines(2375,2375) + """
    if (m_streaming) {
        stop();
        if (m_streaming) return ASE_InvalidMode;
    }
    if (!m_buffers_created) return ASE_OK;
""" + lines(2395,2415) + lines(2435,2438)
core += lines(3062,3213) + method("outputReady")
core = change(core, "    long preroll = 2 * urb_frames;",
              "    long preroll = long(fifoMs) * urb_frames; // WinUSB build profile")
# In our single duplex pump capture is always enqueued before playback.
# NG's 2 ms first-drain floor would force padding on a 1 ms prefill.
# Leave half that prefill for fractional packet and feedback differences.
core = change(core, "    m_fifo_margin = EmuCaptureMarginFrames((int)m_sampleRate);",
              "    m_fifo_margin = fifoMs==1 ? preroll/2 : EmuCaptureMarginFrames((int)m_sampleRate);")
core = change(core, "    long w = m_fifo_write_idx;",
              """    if (FifoAvailable() >= m_fifo_capacity-1) {
        ++m_eng_out->stats.overruns;
        return;
    }
    long w = m_fifo_write_idx;""")
core = change(core, "    long r = m_fifo_read_idx;",
              """    if(take < n_frames) m_eng_out->stats.missing += n_frames - take;
    long r = m_fifo_read_idx;""")
core = change(core, "m_out_channels(2)", "m_out_channels(outputCount)")
core = change(core, "m_in_channels(2)", "m_in_channels(inputCount)")
core = change(core, "info->channel >= 2", "info->channel >= (info->isInput ? inputCount : outputCount)")
core = change(core, "numChannels > 4", "numChannels > inputCount + outputCount")
core = change(core, "bool seen[2][2]", "bool seen[2][inputCount]")
core = change(core, "b.channelNum >= 2", "b.channelNum >= (b.isInput ? inputCount : outputCount)")
core = change(core, ' : "Digital in";', ' : "Backing mix";')
core = change(core, 'void EmuAsioDriver::FireBufferSwitch() {', '''void EmuAsioDriver::FireBufferSwitch() {
#ifdef EMU_PANEL
    if constexpr(!digitalDriver) if(m_eng_out && m_eng_out->prefs.enabled && m_sampleRate!=48000 && m_input_infos) {
        for(long c=0;c<m_in_info_cap;c++)if(m_input_infos[c]){
            auto p=static_cast<int32_t*>(m_input_infos[c]->buffers[m_buffer_idx]);
            for(long i=0;i<m_buffer_size;i++){
                const float f=float(p[i]/2147483648.);
                memcpy(p+i,&f,sizeof f);
            }
        }
    }
#endif''')
core = change(core, '    if (!ChannelNameForPid(m_pid,', '''#ifdef EMU_PANEL
    if constexpr(digitalDriver){
        static const char* const inputs[]={"Analog A","Analog B","S/PDIF L","S/PDIF R"};
        static const char* const outputs[]={"Main L","Main R","S/PDIF L","S/PDIF R"};
        info->channelGroup=info->channel/2;
        info->type=ASIOSTInt32LSB;
        snprintf(info->name,32,"%s",(info->isInput?inputs:outputs)[info->channel]);
    }else{
    if(info->isInput && (m_eng_out ? (!m_eng_out->bridge && m_eng_out->prefs.enabled) : routing::load().enabled))
        info->type=ASIOSTFloat32LSB;
    if (m_eng_out && !m_eng_out->bridge && info->isInput && m_sampleRate==48000) {
        snprintf(info->name,32,"%ld %s",info->channel+1,
                 routing::title(m_eng_out->prefs.row(info->channel)));
        return ASE_OK;
    }
#endif
    if (!ChannelNameForPid(m_pid,''')
core = change(core, "if (m_eng_in && m_num_inputs > 0) {",
              "if (m_eng_in && m_num_inputs > 0 && !m_eng_out->blockIO) {")
core = change(core, "        (int)info->type);\n    return ASE_OK;", "        (int)info->type);\n#ifdef EMU_PANEL\n    }\n#endif\n    return ASE_OK;")
(dst / "physical.inc").write_text(core, encoding="utf-8")
