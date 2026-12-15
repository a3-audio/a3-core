// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "AudioBackend.h"
#include "ConnectionPlan.h"
#include "IoMap.h"
#include "EnginePorts.h"
#include "LinkPass.h"
#include "a3-links/JackLinker.h"
#include <atomic>
#include <memory>
#include <jack/jack.h>

namespace a3app
{
// The rig's backend: a JACK client named "a3-engine" (never REAPER), with the engine's
// named ports, that makes its own links from the I/O map (spec D9).
//
// Threads: the process callback only hands the port buffers to EngineHost::audioCallback;
// the buffer-size, port-registration, xrun and shutdown callbacks only set atomics. Every
// JACK graph call (connect, disconnect, port lists) and every rebuild happens in service(),
// on the message thread.
class JackBackend final : public AudioBackend
{
public:
    // connecting false: --no-connect, the plan is never applied. streams: the Core's AES67 senders (linkMapFor).
    explicit JackBackend (bool connecting, std::vector<a3core::StreamSpec> streams = {});
    ~JackBackend() override;

    juce::Result open (EngineHost&, const AppConfig&) override;
    void close() override;
    BackendStatus status() const override;
    std::vector<std::pair<std::string, std::string>> liveLinks() const override;
    // A new quantum rebuilds the host (no re-fade); a change in the graph applies the connection plan (LinkPass.h).
    void service (double nowSeconds) override;
    void measureRoundTrip() override;
    void measureAnalogChain() override;
    std::optional<ConverterShare> takeNewConverterShare() override;
    // The JACK server went away (it shut the client down): the app ends and its unit restarts it.
    bool lost() const;

private:
    static int processCallback (jack_nframes_t, void*);
    static int bufferSizeCallback (jack_nframes_t, void*);
    static int sampleRateCallback (jack_nframes_t, void*);
    static void registrationCallback (jack_port_id_t, int, void*);
    static void clientRegistrationCallback (const char*, int, void*);
    static void connectCallback (jack_port_id_t, jack_port_id_t, int, void*);
    static int xrunCallback (void*);
    static void shutdownCallback (void*);

    void process (jack_nframes_t);
    bool registerPorts (const PortNames&);
    bool registerLoopPorts (jack_port_t*& in, jack_port_t*& out, const std::string& inName, const std::string& outName);
    void rebuildOnNewQuantumOrRate();
    void applyLinksIfDue (GraphChange, double nowSeconds);   // the map, minus the device while "system" is not the configured one

    const bool connecting;
    const std::vector<a3core::StreamSpec> streams;   // the Core's senders the outputs are linked to
    jack_client_t* client = nullptr;
    EngineHost* host = nullptr;
    IoMap map;
    double sampleRate = 0;

    std::vector<jack_port_t*> inputPorts, outputPorts;   // enginePortNames' order
    jack_port_t* loopIn = nullptr;                       // roundtrip_in / roundtrip_out, only with a loop
    jack_port_t* loopOut = nullptr;
    jack_port_t* analogIn = nullptr;                     // analogtest_in / analogtest_out, only with a chosen pair
    jack_port_t* analogOut = nullptr;
    std::unique_ptr<RoundTripMeter> roundTrip;           // exists while the client is open
    a3::EngineInputs inputs;
    a3::EngineOutputs outputs;
    PortSlots slots;

    std::atomic<int> pendingBlockSize { 0 };        // 0: no change waiting
    std::atomic<int> pendingSampleRate { 0 };
    std::atomic<bool> portsChanged { false };       // a port or a client came or went
    std::atomic<bool> linksChanged { false };       // a link was made or removed
    std::atomic<int> xruns { 0 };
    std::atomic<bool> serverGone { false };
    std::atomic<float> engineBlockMs { 0 };         // the engine's own time for the last block
    std::atomic<jack_nframes_t> lastBlockFrames { 0 };

    std::unique_ptr<a3::links::JackLinker> linker;   // exists while the client is open
    bool linksPlanned = false;
    SpawnRunner runner;                              // pw-metadata, on a pass that reads the device
    LinkPass linkPass { runner };
};
}
