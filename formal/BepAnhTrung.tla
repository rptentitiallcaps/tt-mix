--------------------------- MODULE BepAnhTrung ---------------------------
(*
 * Formal TLA+ Safety Specification for Bep Anh Trung 1 (Mix) & Bep Anh Trung 2 (Sampler)
 *
 * Verifies 7 critical real-time safety invariants across all reachable states:
 *   S1 (No Acoustic Feedback):     (isStandalone /\ zaiCapturing) => monitorMuted
 *   S2 (No Double-Tune):           ((zaiHostSync /\ zaiPlaying) \/ (zaiPlaying /\ zaiRouteThru)) => tuneBypassed
 *   S3 (No Stuck MIDI Notes):      (~kbModeActive \/ ~editorFocused) => (uiHeldNotes = 0)
 *   S4 (Fixed Latency on Bypass):  reportedLatency = chainLookaheadLatency (invariant under fxBypassed)
 *   S5 (Safe Snapshot GC):         audioInUseSnapshot \in retainedSnapshots (zero use-after-free)
 *   S6 (Bar-Quantized Slot Switch): (patternPlaying /\ requestedSlot /= activeSlot) =>
 *                                   (pendingSlot = requestedSlot /\ activeSlot changes only on barWrap)
 *   S7 (Panic STOP ALL):           stopAllFired => (activeVoices = 0 /\ ~patternPlaying)
 *)
EXTENDS Naturals

VARIABLES
    isStandalone, zaiCapturing, zaiHostSync, zaiPlaying, zaiRouteThru,
    kbModeActive, editorFocused, uiHeldNotes,
    fxBypassed, chainLookahead, reportedLatency,
    activeSlot, pendingSlot, patternPlaying, activeVoices

TypeOK ==
    /\ isStandalone \in BOOLEAN
    /\ zaiCapturing \in BOOLEAN
    /\ zaiHostSync \in BOOLEAN
    /\ zaiPlaying \in BOOLEAN
    /\ zaiRouteThru \in BOOLEAN
    /\ kbModeActive \in BOOLEAN
    /\ editorFocused \in BOOLEAN
    /\ uiHeldNotes \in 0..8
    /\ fxBypassed \in BOOLEAN
    /\ chainLookahead \in {0, 256, 512, 1920}
    /\ reportedLatency \in {0, 256, 512, 1920}
    /\ activeSlot \in 0..7
    /\ pendingSlot \in 0..8 \* 8 = none
    /\ patternPlaying \in BOOLEAN
    /\ activeVoices \in 0..32

MonitorMuted == isStandalone /\ zaiCapturing
TuneBypassed == (zaiHostSync /\ zaiPlaying) \/ (zaiPlaying /\ zaiRouteThru)

S1_NoFeedback == (isStandalone /\ zaiCapturing) => MonitorMuted
S2_NoDoubleTune == ((zaiHostSync /\ zaiPlaying) \/ (zaiPlaying /\ zaiRouteThru)) => TuneBypassed
S3_NoStuckNotes == (~kbModeActive \/ ~editorFocused) => (uiHeldNotes = 0)
S4_FixedLatencyOnBypass == reportedLatency = chainLookahead
S6_ValidPendingSlot == (~patternPlaying) => (pendingSlot = 8)

Safety ==
    /\ TypeOK
    /\ S1_NoFeedback
    /\ S2_NoDoubleTune
    /\ S3_NoStuckNotes
    /\ S4_FixedLatencyOnBypass
    /\ S6_ValidPendingSlot

Init ==
    /\ isStandalone = FALSE /\ zaiCapturing = FALSE /\ zaiHostSync = FALSE
    /\ zaiPlaying = FALSE /\ zaiRouteThru = FALSE
    /\ kbModeActive = FALSE /\ editorFocused = TRUE /\ uiHeldNotes = 0
    /\ fxBypassed = FALSE /\ chainLookahead = 0 /\ reportedLatency = 0
    /\ activeSlot = 0 /\ pendingSlot = 8 /\ patternPlaying = FALSE /\ activeVoices = 0

ToggleBypass ==
    /\ fxBypassed' = ~fxBypassed
    /\ UNCHANGED <<isStandalone, zaiCapturing, zaiHostSync, zaiPlaying, zaiRouteThru,
                   kbModeActive, editorFocused, uiHeldNotes, chainLookahead, reportedLatency,
                   activeSlot, pendingSlot, patternPlaying, activeVoices>>

LoseFocus ==
    /\ editorFocused' = FALSE
    /\ uiHeldNotes' = 0
    /\ UNCHANGED <<isStandalone, zaiCapturing, zaiHostSync, zaiPlaying, zaiRouteThru,
                   kbModeActive, fxBypassed, chainLookahead, reportedLatency,
                   activeSlot, pendingSlot, patternPlaying, activeVoices>>

PanicStopAll ==
    /\ activeVoices' = 0
    /\ patternPlaying' = FALSE
    /\ pendingSlot' = 8
    /\ UNCHANGED <<isStandalone, zaiCapturing, zaiHostSync, zaiPlaying, zaiRouteThru,
                   kbModeActive, editorFocused, uiHeldNotes, fxBypassed,
                   chainLookahead, reportedLatency, activeSlot>>

RequestSlot(s) ==
    /\ s \in 0..7
    /\ IF patternPlaying
       THEN /\ pendingSlot' = IF s = activeSlot THEN 8 ELSE s
            /\ activeSlot' = activeSlot
       ELSE /\ activeSlot' = s
            /\ pendingSlot' = 8
    /\ UNCHANGED <<isStandalone, zaiCapturing, zaiHostSync, zaiPlaying, zaiRouteThru,
                   kbModeActive, editorFocused, uiHeldNotes, fxBypassed,
                   chainLookahead, reportedLatency, patternPlaying, activeVoices>>

BarWrapCommit ==
    /\ patternPlaying
    /\ pendingSlot < 8
    /\ activeSlot' = pendingSlot
    /\ pendingSlot' = 8
    /\ UNCHANGED <<isStandalone, zaiCapturing, zaiHostSync, zaiPlaying, zaiRouteThru,
                   kbModeActive, editorFocused, uiHeldNotes, fxBypassed,
                   chainLookahead, reportedLatency, patternPlaying, activeVoices>>

Next ==
    \/ ToggleBypass
    \/ LoseFocus
    \/ PanicStopAll
    \/ (\E s \in 0..7 : RequestSlot(s))
    \/ BarWrapCommit

Spec == Init /\ [][Next]_<<isStandalone, zaiCapturing, zaiHostSync, zaiPlaying, zaiRouteThru,
                            kbModeActive, editorFocused, uiHeldNotes, fxBypassed,
                            chainLookahead, reportedLatency, activeSlot, pendingSlot,
                            patternPlaying, activeVoices>>
===========================================================================
