// ============================================================================
// Dionite — AudioEngine.
//
// File-based playback for the individually authored audio in assets/audio:
//
//   * SFX      — 48 recorded WAV one-shots (sfx_01.wav … sfx_48.wav) played
//                through a small AVAudioPlayer voice pool with per-cue gain,
//                pan and pitch (rate). No runtime synthesis.
//   * Music    — seven recorded loops (music_1 … music_7) selected by the C++
//                core's MusicMood state machine (Hub / Explore / Combat / Boss
//                / Death / Spire / Victory).
//   * Ambience — five recorded biome beds (amb_1 … amb_5) selected by Ambient.
//
// Threading: the C++ core queues cues during dionite_tick() on the main
// thread. `pumpFromCore()` drains them once per frame and starts players on
// the main thread; AVAudioPlayer handles its own audio render thread.
// ============================================================================
import AVFoundation
import Darwin
import Foundation

final class AudioEngine {
    static let shared = AudioEngine()

    private static let maxSoundId: Int32 = 48
    private static let maxSfxVoices = 32

    private struct SfxVoice {
        var id: Int32
        var player: AVAudioPlayer
    }

    // Recorded loop tables; keys mirror dionite::audio::MusicMood / Ambient.
    private static let musicFiles: [Int32: String] = [
        1: "music_1.m4a", // Hub
        2: "music_2.m4a", // Explore
        3: "music_3.mp3", // Combat
        4: "music_4.m4a", // Boss
        5: "music_5.m4a", // Death
        6: "music_6.mp3", // Spire
        7: "music_7.mp3"  // Victory
    ]
    private static let ambienceFiles: [Int32: String] = [
        1: "amb_1.mp3", // Forest
        2: "amb_2.m4a", // Ash
        3: "amb_3.m4a", // Crypt
        4: "amb_4.m4a", // Ice
        5: "amb_5.m4a"  // Sky
    ]

    private var running = false
    private var paused = false

    // Music / ambience players (single loop each, cross-faded on state change).
    private var musicPlayer: AVAudioPlayer?
    private var musicId: Int32 = 0
    private var musicLevel: Float = 0
    private var ambiencePlayer: AVAudioPlayer?
    private var ambienceId: Int32 = 0
    private var ambienceLevel: Float = 0

    // SFX voice pool.
    private var sfxPlayers: [SfxVoice] = []
    private var sfxVoiceCursor = 0
    private var sfxDataCache: [Int32: Data] = [:]

    // Core drain staging (main thread only).
    private var drainIds = [Int32](repeating: 0, count: 96)
    private var drainGains = [Float](repeating: 0, count: 96)
    private var drainPitches = [Float](repeating: 1, count: 96)
    private var drainPans = [Float](repeating: 0, count: 96)

    // Latest state read from the core.
    private var pendingMood: Int32 = 0
    private var pendingBed: Int32 = 0
    private var pendingSfxGain: Float = 1
    private var pendingMusicGain: Float = 0.7
    private var lastPumpTime = ProcessInfo.processInfo.systemUptime

    private init() {}

    // MARK: - Lifecycle

    func start() {
        guard !running else { return }
        let session = AVAudioSession.sharedInstance()
        do {
            try session.setCategory(.playback, mode: .default)
            try session.setActive(true)
        } catch {
            NSLog("AudioEngine: AVAudioSession setup failed: \(error)")
        }
        running = true
        paused = false
        lastPumpTime = ProcessInfo.processInfo.systemUptime
        updateMusicTrack()
        updateAmbienceTrack()
    }

    func pauseEngine() {
        guard running, !paused else { return }
        paused = true
        musicPlayer?.pause()
        ambiencePlayer?.pause()
        for index in sfxPlayers.indices {
            sfxPlayers[index].player.stop()
        }
    }

    func resumeEngine() {
        guard running, paused else { return }
        paused = false
        lastPumpTime = ProcessInfo.processInfo.systemUptime
        _ = musicPlayer?.play()
        _ = ambiencePlayer?.play()
    }

    func stopEngine() {
        guard running else { return }
        running = false
        paused = false
        musicPlayer?.stop()
        musicPlayer = nil
        musicId = 0
        musicLevel = 0
        ambiencePlayer?.stop()
        ambiencePlayer = nil
        ambienceId = 0
        ambienceLevel = 0
        for index in sfxPlayers.indices {
            sfxPlayers[index].player.stop()
        }
        sfxPlayers.removeAll(keepingCapacity: true)
    }

    // MARK: - Main-thread pump

    /// Drains the core's cue queue, refreshes the score state and updates the
    /// looping players. Call once per frame, right after dionite_tick().
    func pumpFromCore() {
        let capacity = drainIds.count
        let drained = drainIds.withUnsafeMutableBufferPointer { ids -> Int32 in
            drainGains.withUnsafeMutableBufferPointer { gains in
                drainPitches.withUnsafeMutableBufferPointer { pitches in
                    drainPans.withUnsafeMutableBufferPointer { pans in
                        dionite_audio_drain(ids.baseAddress, gains.baseAddress,
                                            pitches.baseAddress, pans.baseAddress,
                                            Int32(capacity))
                    }
                }
            }
        }

        pendingMood = dionite_audio_music()
        pendingBed = dionite_audio_ambient()
        pendingSfxGain = dionite_audio_sfx_gain()
        pendingMusicGain = dionite_audio_music_gain()

        if drained > 0 && running && !paused {
            for index in 0..<Int(min(drained, Int32(capacity))) {
                playSfx(id: drainIds[index],
                        gain: drainGains[index],
                        pitch: drainPitches[index],
                        pan: drainPans[index])
            }
        }

        updateLevelsAndTracks()
    }

    // MARK: - Mixer (settings UI)

    struct MixerState {
        var overall: Float
        var music: Float
        var sfx: Float
        var muted: Bool
    }

    func setOverallVolume(_ value: Float) { dionite_audio_set_master(value) }
    func setMusicVolume(_ value: Float) { dionite_audio_set_music_volume(value) }
    func setSfxVolume(_ value: Float) { dionite_audio_set_sfx_volume(value) }
    func setMuted(_ muted: Bool) { dionite_audio_set_muted(muted ? 1 : 0) }

    /// Reads the core's mixer (reflected after a save restores it).
    func mixerState() -> MixerState {
        return MixerState(overall: dionite_audio_master(),
                          music: dionite_audio_music_volume(),
                          sfx: dionite_audio_sfx_volume(),
                          muted: dionite_audio_is_muted() != 0)
    }

    // MARK: - Music / ambience loops

    private func updateLevelsAndTracks() {
        let now = ProcessInfo.processInfo.systemUptime
        let dt = Float(min(max(now - lastPumpTime, 0.0), 0.1))
        lastPumpTime = now
        guard running, !paused else { return }

        updateMusicTrack()
        updateAmbienceTrack()

        let musicTarget: Float = pendingMood > 0 ? pendingMusicGain * 0.62 : 0
        let ambienceTarget: Float = pendingBed > 0 ? pendingMusicGain * 0.42 : 0
        let blend = 1 - expf(-max(dt, 0.001) * 4.0)
        musicLevel += (musicTarget - musicLevel) * blend
        ambienceLevel += (ambienceTarget - ambienceLevel) * blend
        if pendingMood == 0 && musicPlayer == nil { musicLevel = 0 }
        if pendingBed == 0 && ambiencePlayer == nil { ambienceLevel = 0 }
        musicPlayer?.volume = max(0, min(1, musicLevel))
        ambiencePlayer?.volume = max(0, min(1, ambienceLevel))
    }

    private func updateMusicTrack() {
        guard pendingMood != musicId else { return }
        musicPlayer?.stop()
        musicPlayer = nil
        musicId = pendingMood
        musicLevel = 0
        guard pendingMood > 0,
              let file = AudioEngine.musicFiles[pendingMood] else { return }
        guard let player = makeLoopPlayer(subdir: "music", file: file) else {
            NSLog("AudioEngine: missing music asset \(file)")
            return
        }
        musicPlayer = player
        _ = player.play()
    }

    private func updateAmbienceTrack() {
        guard pendingBed != ambienceId else { return }
        ambiencePlayer?.stop()
        ambiencePlayer = nil
        ambienceId = pendingBed
        ambienceLevel = 0
        guard pendingBed > 0,
              let file = AudioEngine.ambienceFiles[pendingBed] else { return }
        guard let player = makeLoopPlayer(subdir: "ambience", file: file) else {
            NSLog("AudioEngine: missing ambience asset \(file)")
            return
        }
        ambiencePlayer = player
        _ = player.play()
    }

    private func makeLoopPlayer(subdir: String, file: String) -> AVAudioPlayer? {
        guard let url = resourceURL(subdir: subdir, name: file),
              let player = try? AVAudioPlayer(contentsOf: url) else { return nil }
        player.numberOfLoops = -1
        player.volume = 0
        player.prepareToPlay()
        return player
    }

    // MARK: - SFX one-shots

    private func playSfx(id: Int32, gain: Float, pitch: Float, pan: Float) {
        guard id > 0, id <= AudioEngine.maxSoundId, gain > 0.0005,
              let data = sfxData(for: id) else { return }

        let clampedPitch = max(0.5, min(2.0, pitch))
        let clampedPan = max(-1, min(1, pan))
        let volume = max(0, min(1, gain * pendingSfxGain * 0.95))

        var index = -1
        // Prefer an idle player that already holds this clip.
        for candidate in sfxPlayers.indices
        where sfxPlayers[candidate].id == id && !sfxPlayers[candidate].player.isPlaying {
            index = candidate
            break
        }
        // Otherwise reuse an idle slot by swapping in a new player for the clip.
        if index < 0 {
            for candidate in sfxPlayers.indices where !sfxPlayers[candidate].player.isPlaying {
                sfxPlayers[candidate].player.stop()
                guard let player = makeSfxPlayer(data: data) else { return }
                sfxPlayers[candidate] = SfxVoice(id: id, player: player)
                index = candidate
                break
            }
        }
        // Grow the pool until full, then steal round-robin.
        if index < 0 {
            if sfxPlayers.count < AudioEngine.maxSfxVoices {
                guard let player = makeSfxPlayer(data: data) else { return }
                sfxPlayers.append(SfxVoice(id: id, player: player))
                index = sfxPlayers.count - 1
            } else if !sfxPlayers.isEmpty {
                sfxVoiceCursor = (sfxVoiceCursor + 1) % sfxPlayers.count
                sfxPlayers[sfxVoiceCursor].player.stop()
                guard let player = makeSfxPlayer(data: data) else { return }
                sfxPlayers[sfxVoiceCursor] = SfxVoice(id: id, player: player)
                index = sfxVoiceCursor
            }
        }
        guard index >= 0 else { return }

        let player = sfxPlayers[index].player
        player.stop()
        player.enableRate = true
        player.currentTime = 0
        player.rate = clampedPitch
        player.pan = clampedPan
        player.volume = volume
        _ = player.play()
    }

    private func makeSfxPlayer(data: Data) -> AVAudioPlayer? {
        guard let player = try? AVAudioPlayer(data: data) else { return nil }
        player.enableRate = true
        player.numberOfLoops = 0
        player.prepareToPlay()
        return player
    }

    private func sfxData(for id: Int32) -> Data? {
        if let cached = sfxDataCache[id] { return cached }
        let file = String(format: "sfx_%02d.wav", id)
        guard let url = resourceURL(subdir: "sfx", name: file),
              let data = try? Data(contentsOf: url) else {
            NSLog("AudioEngine: missing sfx asset \(file)")
            return nil
        }
        sfxDataCache[id] = data
        return data
    }

    // MARK: - Bundle lookup

    private func resourceURL(subdir: String, name: String) -> URL? {
        let nsName = name as NSString
        if let resources = Bundle.main.resourceURL {
            let url = resources
                .appendingPathComponent("assets/audio")
                .appendingPathComponent(subdir)
                .appendingPathComponent(name)
            if FileManager.default.fileExists(atPath: url.path) {
                return url
            }
        }
        return Bundle.main.url(forResource: nsName.deletingPathExtension,
                               withExtension: nsName.pathExtension,
                               subdirectory: "assets/audio/\(subdir)")
    }
}
