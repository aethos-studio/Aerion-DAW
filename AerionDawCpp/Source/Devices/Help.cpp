#include "Help.h"

namespace Devices
{
static const std::map<juce::String, Help>& pages()
{
    static const std::map<juce::String, Help> all {
    { "eq", {
        "Makes parts of a sound louder or quieter: less rumble, more bite, room for the singer. The moving shape behind the curve is the sound itself.",
        { "Play the track and drag a numbered point. Up is louder, down is quieter; left is bass, right is treble.",
          "To find something ugly, lift a point high, move it sideways until the problem jumps out, then pull it down there.",
          "Turn the mouse wheel over a point to make it wider or narrower. Double-click a point to undo it.",
          "Points 1 and 7 cut everything below or above them. Drag one to switch it on." },
        { { "Heavy guitars", "Cut below 80 to 100 Hz so the bass guitar and kick have room, and above 10 kHz to lose fizz. If it sounds boxy, cut a little around 300 to 500 Hz." },
          { "Metal kick", "Lift around 60 Hz for weight, cut deeply around 350 to 400 Hz, and lift 4 to 6 kHz for the click." },
          { "Vocals over a loud band", "Cut below 100 Hz and lift 3 to 5 kHz a little. Cutting the same area a little on the guitars often works better." } },
        { { "*_on", "Switches this cut on or off." }, { "*_f", "Where the point works: low numbers are bass, high numbers are treble." },
          { "*_g", "How much louder or quieter this area gets." }, { "*_q", "How narrow the change is. High numbers touch only a small area." },
          { "*_s", "How steeply the cut falls. 24 dB removes more." }, { "out", "The level after the EQ. Use it to compare fairly, at the same loudness." } } } },

    { "compressor", {
        "Turns loud moments down so the whole part sits at a steady level. It can also add punch.",
        { "Play the loudest part and drag the white line down until the yellow at the top shows 3 to 6 dB.",
          "Drag the curve on the right for how strongly loud parts are held back.",
          "Turn up Makeup until it is as loud as before, then switch the plugin off and on to compare." },
        { { "Screams and rock vocals", "Fast Attack (1 to 3 ms), Ratio of 6:1 or more. Try two compressors in a row, each doing about half." },
          { "Snare that cracks", "Slower Attack (15 to 30 ms) lets the hit through before the rest is turned down." },
          { "Bass guitar", "Ratio 4:1 to 6:1 and 5 to 8 dB of reduction keeps every note equally loud under the guitars." },
          { "Bass that steps aside for the kick", "Choose the kick as sidechain source on the plugin, switch Sidechain on, and lower the line." } },
        { { "thr", "Sound louder than this is turned down." }, { "ratio", "How strongly. At 4:1, a sound 4 dB over the line comes out 1 dB over it." },
          { "knee", "How gradually it starts around the line. High is smoother, 0 is abrupt." }, { "att", "How quickly it reacts. Slower lets the first hit through, which adds punch." },
          { "rel", "How quickly it lets go. Too fast can sound rough, too slow makes everything quieter." }, { "det", "Peak follows single hits; RMS follows loudness, which is gentler." },
          { "scf", "Ignores bass below this when deciding what is loud, so a kick does not pull everything down." }, { "sc", "Listen to another track instead of this one. Choose the track in the plugin's sidechain menu." },
          { "gain", "Brings the level back up afterwards." }, { "mix", "Blends the untouched sound back in. Lower values keep the life in drums." } } } },

    { "gate", {
        "Silences a track when nobody is playing: amp hiss between riffs, cymbals leaking into a tom microphone.",
        { "Play a part with a gap in it.", "Drag the white line up until the noise in the gap disappears, but the notes still start cleanly.",
          "If note ends are cut off, raise Release or lower the line a little." },
        { { "Tight metal riffs", "Put the Gate before the amp, with Attack below 1 ms and Release of 30 to 60 ms. Ironmaw, the guitar amp, also has a gate built in." },
          { "Toms", "Hold of about 100 ms and Release of 200 ms, so each tom rings and the cymbals stay out." } },
        { { "thr", "Quieter than this is silenced." }, { "range", "How far down it is turned. Small values sound more natural than full silence." }, { "att", "How fast it opens. Fast keeps the pick or stick attack." },
          { "hold", "How long it stays open at least." }, { "rel", "How slowly it closes." }, { "sc", "Open and close with another track instead of this one." } } } },

    { "deesser", {
        "Turns down harsh S and T sounds in a voice, only while they happen. Also good on harsh cymbals.",
        { "Loop a line with sharp S sounds.", "Drag the point to where the picture jumps up on each S, usually between 5 and 8 kHz.",
          "Lower it until the S sounds are tamed. If the singer starts to lisp, go back up or lower Range.", "Listen plays only the part it works on." },
        { { "Screams", "Screams are harsh lower down: try 3 to 5 kHz." }, { "Harsh cymbals", "Around 4 kHz with a Range of 5 to 8 dB." } },
        { { "f", "It works on everything above this." }, { "thr", "How loud an S must be before it is turned down. Lower catches more." }, { "range", "The most it may turn down." }, { "listen", "Hear only the part it works on. Switch it off again afterwards." } } } },

    { "limiter", {
        "Makes a mix louder without ever going over a level you choose. Goes last, usually on the Master.",
        { "Put it last on the Master and leave the Ceiling at -1 dB.", "Drag up from the bottom of the picture until the song is loud enough.", "If drums lose their punch or it sounds crushed, go back a little." },
        { { "Rock", "3 to 5 dB of reduction in the loudest chorus is a normal amount." }, { "Metal", "Often more, with Release near 50 ms. Control the snare and kick on their own tracks first, so the limiter has less to do." } },
        { { "in", "How much louder the sound is made before it is limited." }, { "ceil", "The highest level that comes out. -1 dB is safe for streaming." }, { "rel", "How quickly it recovers after a peak. Faster is louder, slower is cleaner." } } } },

    { "mastering", {
        "Finishes a song: it listens to your mix, compares it with a style or a song you like, and sets tone, width, dynamics and loudness for you.",
        { "Put it last on the Master, with no limiter after it.", "Play the loudest part of the song and press Listen. After 20 seconds it works out the settings.",
          "Auto finds the styles your song is closest to and aims between them. Choose one at the top to compare: each is ready at once.", "It also makes the song as loud as finished songs like it. Turn Loudness up or down from there, and the Match knobs down if it changes your mix too much.",
          "Switch Same Loudness and Original on and off to hear whether it is really better, and not only louder." },
        { { "Streaming", "Set Loudness back to -14 LUFS after listening, with Ceiling at -1 dB. Louder songs are turned down by the services." }, { "Rock and metal", "Loudness from -10 to -8 LUFS. If Peaks turned down by goes above 6 dB, control the drums in the mix first." },
          { "Match a song", "Press Match a Song or drop a file on the picture. It copies the tone, width and dynamics, and the loudness up to -9 LUFS, unless you have set Loudness yourself." } },
        { { "style", "What your song is measured against. Auto picks the closest, Reference is the song you chose." }, { "tone", "How much of the tone correction is used. A style corrects only what seems wrong, as good songs differ; Reference copies the tone of the song you chose." }, { "width", "How far the stereo width moves towards the style, in four bands. A mono song stays mono." },
          { "dyn", "How much loud moments are evened out, in four bands, where they stand out more than the style's." }, { "stab", "Turns down frequencies that stick out harshly, only while they do." },
          { "impact", "Brings out the first moment of drums and picked notes. Too much makes the limiter work harder." }, { "clarity", "Fills holes between 700 Hz and 6 kHz, where voices and guitars are understood, only while they are there." },
          { "vocal", "Raises or lowers the range of the voice in the middle of the stereo picture. Other sounds there move with it." }, { "low", "More or less bass, to taste." }, { "high", "More or less treble, to taste." },
          { "loud", "How loud the part it listened to comes out. Listen sets it for the style, until you choose your own. The whole song measures a little quieter, as it has softer parts." }, { "ceil", "The highest peak that comes out, also between the samples. -1 dB is safe for streaming." } } } },

    { "saturator", {
        "Adds warmth, edge or full distortion by bending the wave, as overloaded tape, tubes or circuits do.",
        { "Choose a character at the top.", "Drag the wave up until you hear it, then turn Output down to the level you had before.", "Use Mix to blend the clean sound back in." },
        { { "Bass guitar in a metal mix", "Tube, a lot of Drive and a Mix near 50 %. The clean half keeps the low end, the dirty half is heard between the guitars." },
          { "Snare and drum bus", "Hard Clip with a few dB of Drive removes peaks without a limiter's pumping." }, { "Vocals", "Tube with a Mix of 20 to 40 % helps a voice cut through loud guitars." } },
        { { "type", "Tape is smooth, Tube is uneven and warm, Soft Clip is firm, Hard Clip is harsh, Fold is wild." }, { "drive", "How hard the sound is pushed into the distortion." },
          { "tone", "Darker to the left, brighter to the right, for the distorted sound only." }, { "out", "Level of the distorted sound." }, { "mix", "How much is distorted and how much stays clean." } } } },

    { "delay", {
        "Repeats the sound as echoes, in time with the song if you like.",
        { "Drag the first echo sideways to set the time and up for more repeats.", "Set how loud the echoes are with Mix.", "Switch Sync off for a free time in milliseconds." },
        { { "Guitar solo", "1/4 with 3 or 4 repeats, High Cut around 4 kHz and some Duck, so the echoes come up between phrases." },
          { "Post-rock guitars", "1/8D with Ping Pong and a lot of Feedback, followed by Stonehall." }, { "Slapback vocals or guitar", "Sync off, 80 to 120 ms, almost no Feedback." } },
        { { "sync", "Keeps the echoes in time with the song." }, { "note", "The time between echoes as a note length. D is dotted, T is a triplet." }, { "time", "The time between echoes when Sync is off." },
          { "fb", "How much of each echo is repeated. High values go on for a long time." }, { "pp", "Echoes jump between left and right." }, { "lc", "Takes bass out of the echoes, so they do not get muddy." },
          { "hc", "Takes treble out of the echoes, so they sit further back." }, { "mod", "Makes the pitch waver, like an old tape machine." }, { "duck", "Turns the echoes down while you play and up when you stop." }, { "mix", "How loud the echoes are against the direct sound." } } } },

    { "reverb", {
        "Puts a sound in a room, from a small booth to an endless hall.",
        { "Drag the point sideways for how long the sound rings on, and up for a bigger room.", "Turn Mix up until you notice it, then down a little.", "To share one reverb between tracks, put it on a bus with Mix at 100 % and use sends." },
        { { "Big rock snare", "Decay 1.5 to 2 s, Low Cut at 300 Hz, so the kick stays dry." }, { "Fast metal", "Keep it short, under 1 s, or leave it off the guitars: long tails blur fast playing." },
          { "Vocals", "20 to 40 ms of Pre-Delay keeps the words clear in front of the reverb." } },
        { { "size", "How big the room is." }, { "decay", "How long the sound rings on." }, { "pre", "A gap before the reverb starts, which keeps the direct sound clear." }, { "damp", "How quickly the treble fades. High is like a room with carpets." },
          { "lc", "Takes bass out of the reverb." }, { "hc", "Takes treble out of the reverb." }, { "width", "How wide the reverb is, from the middle to fully left and right." }, { "mix", "How much reverb against the direct sound." } } } },

    { "ambience", {
        "A reverb for places that do not exist: tails of up to a minute, a slow bloom behind every note, a shimmer that climbs, and Freeze to hold a moment. For intros, clean guitars, voices, whistles and harps. For ordinary rooms and plates, use Stonehall.",
        { "Choose a space at the top, or a preset.", "Drag the light in the picture sideways for a longer tail, and up for a larger space.", "Turn Mix up until the sound stands in the space. Up to 50 % the direct sound stays at full level.",
          "Bloom makes the tail swell in slowly behind the note, and Shimmer adds higher or lower octaves to it.", "Double-click the picture, or switch on Freeze, to hold what is sounding. You can play over it, and what you play stays dry." },
        { { "A clean guitar intro", "Clean Guitar Drift. Duck keeps the picked notes clear and lets the space rise in the gaps." }, { "A chord that becomes a pad", "Play it into Event Horizon, switch on Freeze while it rings, and play over it. Draw Freeze as automation to do it in the song." },
          { "Celtic whistle or harp", "Whistle over the Glen, or Vespers with Decay at 5 s." }, { "Dark and heavy", "The Deep Lake under a slow riff's lead guitar, never on the rhythm guitars: long tails blur them." }, { "To share it", "Put it on a bus with Mix at 100 % and use sends." } },
        { { "space", "The kind of place: it sets how large the space is by nature, and how long lows and highs last in it." }, { "size", "How large the space is. Large spaces answer later and in waves." }, { "decay", "How long the sound takes to die away." }, { "pre", "A gap before the space answers, which keeps the direct sound clear." },
          { "bloom", "How slowly the tail swells in behind the note. At 0 it answers at once." }, { "shim", "How much of the tail is raised or lowered in pitch each time it goes round." }, { "up", "Where Shimmer goes: up, down, or both." }, { "mot", "How much the space moves. It makes the tail wide and alive; very high it wavers in pitch." }, { "speed", "How fast it moves." },
          { "lows", "How long the bass lasts, against the rest of the tail." }, { "highs", "How long the treble lasts, against the rest of the tail." }, { "lc", "Takes bass out before the sound enters the space." }, { "hc", "Takes treble out of the reverb." },
          { "freeze", "Holds what is sounding without end. New notes do not enter until you switch it off." }, { "duck", "Turns the reverb down while you play and lets it rise in the gaps." }, { "width", "How wide the reverb is. Above 100 % is wider than the sound itself." }, { "mix", "How much reverb against the direct sound. The direct sound only gets quieter above 50 %." } } } },

    { "voidtide", {
        "Echoes in time with the song that slowly lose their shape and become a place. From a clear row of repeats to a cloud that hangs in the air for a minute. For plain echoes use Echowraith; for a space without echoes, Everdeep.",
        { "Choose a tide at the top, or a preset.", "Drag the point in the picture sideways for the time between echoes, and up for more of them. The rings light up one after the other, as the echoes come.", "With Scatter at 0 it is one clear echo. Turn it up and the echo splits into eight that feed each other.",
          "Blur softens every echo a little more each time it goes round, until it is only a cloud.", "Double-click the picture, or switch on Hold, to keep the cloud as it is and play over it." },
        { { "A clean guitar that floats", "Clean Guitar Galaxy. Duck lets the picked notes through and brings the cloud up in the gaps." }, { "A solo", "Solo over the Abyss: clear repeats that melt behind the melody." }, { "The silence after a breakdown", "Breakdown Aftermath on the last chord only: draw Mix as automation." },
          { "One note becomes a pad", "Supernova Tail or Ghost Choir on a voice, a whistle or a guitar with the volume swelled in." }, { "Something uneasy", "Sinking Ship: every echo is a semitone lower than the last." }, { "To share it", "Put it on a bus with Mix at 100 % and use sends." } },
        { { "tide", "Where the echoes go when they scatter. Beacon: to even steps of the beat. Drift: close together. Swarm: all over. Undertow: a slow, dense swell. Maelstrom: wild and moving." }, { "sync", "Keeps the echoes in time with the song." }, { "note", "The time between echoes as a note length, up to four seconds. D is dotted, T is a triplet." }, { "time", "The time between echoes when Sync is off. Very short times ring like metal." },
          { "fb", "How much of each echo comes back. At 100 % it goes on for ever." }, { "scat", "Pulls the eight echoes apart in time, and lets them feed each other." }, { "blur", "Softens the start of every echo, more with each repeat." }, { "sink", "Every echo is this much higher or lower than the one before." }, { "mot", "How much the times waver. Wide and alive; very high it wavers in pitch." }, { "speed", "How fast they waver." },
          { "lc", "Takes bass out of every repeat." }, { "hc", "Takes treble out of every repeat, so later echoes are darker." }, { "hold", "Keeps what is sounding without end. New notes stay outside." }, { "duck", "Turns the echoes down while you play and lets them rise in the gaps." }, { "width", "How wide the echoes are. Above 100 % is wider than the sound itself." }, { "mix", "How loud the echoes are against the direct sound. The direct sound only gets quieter above 50 %." } } } },

    { "modulation", {
        "Makes a sound move: chorus, flanger, phaser, vibrato and tremolo.",
        { "Choose an effect at the top.", "Drag the wave sideways for speed and up for depth.", "Use Mix to set how clear the effect is." },
        { { "Clean guitar, 80s style", "Chorus, slow and wide, before Stonehall." }, { "A riff that sweeps", "Flanger or Phaser, very slow, for a few bars. Automate Mix to bring it in." }, { "Surf and blues guitar", "Tremolo at 4 to 7 Hz with Stereo at 0." } },
        { { "type", "The kind of movement. Vibrato changes the pitch, Tremolo the volume." }, { "depth", "How strong the movement is." }, { "fb", "Makes flanger and phaser sharper and more metallic." }, { "sync", "Keeps the movement in time with the song." },
          { "note", "How long one movement takes when Sync is on." }, { "rate", "Movements per second when Sync is off." }, { "spread", "How differently left and right move. High is wide." }, { "mix", "How much of the effect you hear." } } } },

    { "pump", {
        "Dips the volume on every beat, as if a kick drum pushed the sound away. It follows the song's tempo and works while the song plays.",
        { "Choose how often it dips with Every.", "Drag the left end of the curve down for a deeper dip, and the right part to bend the way back." },
        { { "Dance and pop", "Every 1/4 on pads and bass." }, { "Industrial and modern metal", "Short values such as 1/8 or 1/16 with a hard shape chop a synth or a held guitar chord into a rhythm." } },
        { { "note", "How often the volume dips." }, { "depth", "How far it dips. 100 % goes to silence." }, { "hold", "How long it stays down before it comes back." }, { "curve", "The shape of the way back: early or late." }, { "off", "Moves the dip earlier or later against the beat." } } } },

    { "utility", {
        "Small jobs: level, balance, stereo width, mono, and fixing phase.",
        { "Drag outwards in the picture for a wider sound, inwards for a narrower one.", "Switch Mono on now and then to check that nothing important disappears." },
        { { "Double-tracked guitars", "Record the part twice and pan the takes hard left and right. On their bus, 110 to 130 % Width with Bass Mono near 150 Hz keeps the low end solid." },
          { "Two microphones on one snare or cabinet", "If the sound is thin with both on, switch Invert L and Invert R on for one of them." } },
        { { "gain", "Louder or quieter." }, { "pan", "Balance between left and right." }, { "width", "0 % is mono, 100 % is unchanged, 200 % is very wide." }, { "bass", "Everything below this is put in the middle." },
          { "mono", "Makes the sound mono." }, { "swap", "Swaps left and right." }, { "inl", "Turns the left channel's wave upside down." }, { "inr", "Turns the right channel's wave upside down." } } } },

    { "synth", {
        "A synthesizer for basses, pads, organs, strings, leads and effects.",
        { "Choose a preset and play the keys at the bottom, or a MIDI clip on the track.", "Click a wave to change it. Drag it for thickness (oscillator 1) or for pitch and level (oscillator 2).",
          "Drag the filter's point left for a darker sound. The two shapes on the right set how brightness and volume change after a key is pressed.", "Every setting is on the panel. The wheels left of the keys bend the pitch and add vibrato.", "Riffs opens ready-made chords, arpeggios, leads and basslines. Click one to hear it with your sound, choose your Key, then press Add to Track." },
        { { "Under heavy guitars", "The preset Bass Under Guitars doubles the bass guitar and fills the low end." }, { "Before a breakdown", "Breakdown Sub Drop: one long low note on the first hit." }, { "Behind a chorus", "Dark Strings or Rock Organ, quietly, with a Reverb." } },
        { { "w1", "The basic wave. Saw is bright, Square hollow, Triangle soft, Sine pure." }, { "uni", "How many copies of oscillator 1 play together. More is thicker." }, { "det", "How far the copies are out of tune with each other." },
          { "w2", "The second oscillator's wave." }, { "p2", "The second oscillator's pitch against the first." }, { "f2", "Fine tuning of the second oscillator, for a gentle movement." }, { "l2", "How loud the second oscillator is." },
          { "sub", "Adds a sine an octave below." }, { "noise", "Adds hiss, for breath and drums." }, { "ft", "Low lets bass through, High lets treble through, Band only the area around the cutoff." }, { "cut", "Where the filter starts to cut. Lower is darker." },
          { "res", "Emphasises the area at the cutoff, up to a whistle." }, { "env", "How much the filter shape opens or closes the filter." }, { "key", "Makes higher notes brighter." },
          { "fa", "How long the filter takes to open." }, { "fd", "How long it takes to fall back." }, { "fs", "How open it stays while a key is down." }, { "fr", "How long it takes to close after a key is let go." },
          { "aa", "How long the sound takes to fade in." }, { "ad", "How long it takes to fall to the sustain level." }, { "as", "How loud it stays while a key is down." }, { "ar", "How long it rings after a key is let go." },
          { "lr", "Speed of the slow wave that moves pitch or filter." }, { "lp", "Vibrato: how much the pitch moves." }, { "lc", "How much the filter moves." }, { "drv", "Pushes the oscillators into the filter: warm, then rough." }, { "cho", "Makes the sound wide and thick with two moving copies." }, { "dly", "Echoes on dotted eighth notes of the song's tempo, left and right in turn." }, { "rev", "A large room around the sound." }, { "gl", "Notes slide into each other over this time." }, { "mono", "One note at a time, for basses and leads." }, { "gain", "Output level." } } } },

    { "sampler", {
        "Plays any sound file on the keys: a drum hit, a chord, a scream, a riser.",
        { "Drop a sound on the picture, or click Load.", "Play the keys at the bottom. Root Note is the key that plays it at its own pitch.", "Drag the two white lines to choose the part that plays.", "Collect and Save copies the sound into the project's folder.", "Riffs opens ready-made chords and melodies to play your sound with." },
        { { "Breakdown impact", "Load a boom, switch One Shot on, and play it one or two octaves below the Root Note." }, { "Reverse cymbal", "Load a cymbal, switch Reverse on, and place the note so that it ends where the chorus starts." } },
        { { "root", "The key that plays the sound at its own pitch." }, { "tune", "Fine tuning." }, { "start", "Where the sound starts." }, { "end", "Where it ends." }, { "loop", "Repeats the part between the lines while a key is down." },
          { "shot", "Plays the whole sound, however short the note is." }, { "rev", "Plays it backwards." }, { "a", "How long it takes to fade in." }, { "d", "How long it takes to fall to the sustain level." }, { "s", "How loud it stays while a key is down." },
          { "r", "How long it rings after a key is let go." }, { "cut", "Takes treble away. Lower is darker." }, { "gain", "Output level." } } } },

    { "drums", {
        "A drum kit in a room, seen and heard from the drummer's seat. Rock and Metal are real drums, recorded with microphones close to each drum and above the kit, soft to hard, several times each, so repeated notes sound like a drummer. Electronic is calculated.",
        { "Press Beats for ready-made grooves and fills, from rock and metalcore to jazz and house. Click one to hear it, then press Add to Track, or drag it to the Timeline.", "Choose a kit at the top and click the drums and cymbals. The buttons under the kit play every sound too; clicking higher on them hits harder.", "What you clicked last is selected: its level, tuning and length are the first controls below.",
          "Mix it like a recording: Close Mics for body, Overheads for cymbals and air, Room and Room Size for space, Attack for the stick, Punch for weight, Brightness for treble.", "For more aggression, start with Snare Bite, Cymbal Bite and Hit Hardness, or with the presets Snare Cannon, Broken Glass, Iron Fist and Breakdown.", "For toms like thunder, turn up Tom Layers: every tom you play then has big low drums under it, struck by several drummers. War Depth sets how deep they go and Drummers how many there are. War Low, War Mid, War High, War Rim and Thunder play the same drums on their own, one note for a whole layered hit.",
          "Drop a sound file on a drum to use it there. Right-click the drum to go back to the kit's sound.",
          "In a MIDI clip the drums are on the standard notes: kick C2 (36), side stick C#2 (37), snare D2 (38), clap D#2 (39), rimshot E2 (40), closed hat F#2 (42), foot hat G#2 (44), open hat A#2 (46), toms A2 (45), B2 (47) and D3 (50), crash C#3 (49), ride D#3 (51), china E3 (52), ride bell F3 (53). The larger kit adds: kick 2 B1 (35), floor tom F2 (41), stack G3 (55), crash 2 A3 (57), sizzle crash A#3 (58), sizzle ride B3 (59), small tom C4 (60), loose hat C#4 (61), ride edge D4 (62), side snare D#4 (63). The war drums are below the kit: War Low C1 (24), War Mid D1 (26), War High E1 (28), War Rim F1 (29), Thunder G1 (31)." },
        { { "War drums", "The preset War Thunder, and the War Drums patterns in Beats. Keep the notes far apart: big drums need time to ring. Save Thunder for the first beat of a new part." }, { "Bigger tom fills", "Keep your own preset and only turn Tom Layers up to about 60 %." },
          { "Double kick", "The preset Blast Beats has a short kick, so fast notes stay separate." }, { "Doom and sludge", "Sludge / Doom: tuned down, long and roomy." }, { "Programming that sounds played", "Vary the velocity. Every strength is another recording, not the same one at another volume." },
          { "Ghost notes and accents", "Whisper to War, or turn Dynamics above 100 %. It needs a pattern with soft and hard notes." }, { "Every hit full force", "No Mercy: Dynamics almost at 0 and Hit Hardness at 100 %." },
          { "Drums that cut through heavy guitars", "Polished Steel, or turn Attack up to 80 and add 2 or 3 dB of Brightness." }, { "Big choruses", "Automate Room and Room Size, so the kit opens up when the chorus starts." },
          { "Louder and closer", "Turn Punch up and Overheads down, or follow it with a Saturator on Hard Clip." } },
        { { "kit", "The drums that play. Rock is a big, open kit; Metal is tight and bright." },
          { "mk", "Puts another bass drum in the kit. Works with every kit, also the electronic one." }, { "ms", "Puts another snare in the kit, with its own rimshot. 22 in is a huge drum with snare wires." }, { "mt", "Open toms ring long, tight ones are short with more stick." }, { "mc", "Takes the cymbals and hats of the other kit." }, { "close", "The microphones at each drum: attack and body." }, { "over", "The microphones above the kit: cymbals, air, and the kit as a whole." }, { "room", "How much of the room around the kit you hear." },
          { "size", "From a small, tight room to a big hall. You hear it once Room is up." }, { "attack", "Brings out the moment the stick hits, and adds a click to kick, snare and toms. Turn it up when drums get lost behind guitars." },
          { "punch", "Adds a squeezed copy of the kit under it, for weight. The attack stays." }, { "bright", "More or less treble for the whole kit." },
          { "sbite", "Overdrives the snare, with more crack and longer wires. Also works on rimshot, side stick and clap." }, { "cbite", "Overdrives hats, crash, ride and china: a harder clang and a louder wash." },
          { "wlay", "Puts war drums under every tom you play. 0 % is the plain kit." }, { "wdep", "The low end of the war drums: the deep drums and the tone you feel more than hear." }, { "wply", "From a few drummers playing exactly together to a whole line of them, wide and a little apart." },
          { "dyn", "The difference between soft and hard notes. 100 % is natural, 200 % makes accents jump out, 0 % makes every hit equally loud." }, { "hard", "The drummer hits harder without getting louder: soft notes use recordings of harder strokes." }, { "*l", "How loud this drum is." }, { "*t", "Tunes this drum up or down." }, { "*d", "How long this drum rings. 100 % is its normal length." },
          { "view", "Drummer: hats on the left and floor toms on the right, as in the picture. Audience: the other way round, as heard from in front of the stage. Presets leave it alone." }, { "drive", "Pushes the whole kit into a soft distortion, for more aggression." }, { "gain", "Output level of the whole kit." } } } },

    { "bass", {
        "Two real bass guitars, played with the fingers and recorded note by note, with an amp after them. From soft and round to a metal grind.",
        { "Click the strings on the neck, play the keys, or use a MIDI clip. The lowest string of a four-string bass is E1 (28); lower notes work too.", "Shape the playing with Finger and Palm Mute, then the amp with Grit and the tone controls.", "Harder notes are different recordings, so vary the velocity in the clip.", "Slide, release and tuning are behind More.", "Riffs opens ready-made bass lines by style. Choose your Key, click one to hear it, then press Add to Track." },
        { { "Under heavy guitars", "Metal Grind or Metalcore Low (drop C). Follow the kick drum with short notes." }, { "Old soul", "Motown Mute, with a few notes a bar." }, { "A soft bass under a ballad", "Velvet or Under the Ballad: flatwound strings, without the click of the finger." }, { "With a bass amp plugin instead", "Set Grit to 0 and put Ironmaw after it, on Bass with the Bass 8x10." } },
        { { "strs", "Roundwound strings are bright and growl. Flatwound ones are soft and round, with hardly any finger noise." }, { "mute", "Rests the hand on the strings: shorter and darker." }, { "fing", "How much of the finger and string noise you hear. Low is round, high is bright and clanky." }, { "gl", "Notes slide into each other over this time." }, { "r", "How long a note rings after it ends." },
          { "tune", "Tunes the whole bass. -4 is drop C on the lowest string." }, { "mono", "A new note ends the one before, as on one string. Switch it off for chords." }, { "grit", "Distortion on the upper part of the sound. The low end stays clean." }, { "bass", "Low end." }, { "mid", "Middle. Up to be heard on small speakers, down to make room for guitars." },
          { "treb", "Treble: string and pick noise." }, { "comp", "Evens out loud and soft notes." }, { "gain", "Output level." } } } },

    { "guitar", {
        "Real guitars, recorded note by note: an electric one straight from its pickup, with the amps of Ironmaw after it, and two acoustic ones in front of a microphone. One guitarist or two, from fingerpicking to a wall of metal.",
        { "Click the strings on the neck, play the keys, or use a MIDI clip. The open low string is E2 (40); lower notes work too.", "Choose the Guitar: Electric, Steel Acoustic or Nylon Acoustic. The acoustic ones need no amp, so Amp, Gain, Boost, Gate and Cabinet do nothing for them; Bass, Middle, Treble and Room still do.", "Choose at the top what one key plays: a single note, octaves, a power chord or a whole chord across all six strings. For power chords you only write the lowest note.", "Double adds a second guitarist who plays other takes through an amp of their own: one on the left, one on the right.",
          "With Mute Soft Notes on, notes softer than 70 are palm-muted and the rest ring. That is how to write a riff: quiet notes chug, loud notes are the accents.", "Riffs opens ready-made guitar parts by style. Choose your Key, click one to hear it, then press Add to Track." },
        { { "Metalcore rhythm", "Drop C Hammer or Black Feather, with Grimroot on Metalcore Low (drop C) playing the same notes an octave lower." }, { "A clean intro", "Glass Morning or Lonely Lighthouse, then Voidtide or Everdeep after it." }, { "A solo", "Raven's Cry. Overlapping notes slide, and the modulation wheel adds vibrato." }, { "With your own amp plugin or a capture", "Set Amp to No Amp and put Ironmaw after it. Turn Double off then, or use two tracks." } },
        { { "wood", "Which guitar: the electric one, or an acoustic one with steel or nylon strings." }, { "play", "What one key plays. Power chords add a fifth and an octave above. Minor and Major Chords strum all six strings." }, { "mute", "Rests the palm on the strings: darker and shorter." }, { "soft", "Palm-mutes notes with a velocity below 70 and plays them as loud as the others." }, { "pick", "How hard and bright the pick is." }, { "strum", "The time between the strings of a chord." }, { "vib", "Vibrato that comes in shortly after the note begins. The modulation wheel adds more." }, { "gl", "Notes slide into each other over this time." }, { "r", "How long a note rings after it ends." },
          { "tune", "Tunes the whole guitar. -4 is drop C on the lowest string." }, { "mono", "A new note ends the one before, for solos." }, { "model", "The amp. No Amp is the plain sound of the pickup." }, { "drive", "How hard the amp distorts." }, { "bass", "Low end of the amp." }, { "mid", "Middle of the amp. Up to be heard, down for a scooped sound." }, { "treb", "Treble of the amp." }, { "bon", "A pedal before the amp that keeps low, fast notes tight." }, { "gon", "Silences the hiss between notes." }, { "cab", "The speaker cabinet." },
          { "twin", "The second guitarist: 0 % is one guitar in the middle, 100 % is one on each side." }, { "room", "The room around the cabinets." }, { "gain", "Output level." } } } },

    { "piano", {
        "Three pianos: a recorded concert grand, a recorded old upright, and an electric piano with tines. All three pedals work, the strings answer each other, and you hear the keys and the pedal.",
        { "Choose a piano at the top and play the keys, or use a MIDI clip.", "How hard you play changes the tone as well as the loudness. If it is too quiet or too loud under your hands, turn Touch until it feels right.",
          "The sustain pedal can be half down: the notes then fade slowly. The soft pedal and the middle pedal, which keeps only the notes you are holding, work too. In the Piano Roll they are the controllers 64, 67 and 66.",
          "Riffs has ballads, pop, blues and more. Choose your Key, click one to hear it, then press Add to Track." },
        { { "A quiet intro before a heavy riff", "Breakdown Keys or Ivory Grave on low octaves, with the pedal down. Cut everything at once when the guitars come in." }, { "A close, intimate piano", "Felt at Midnight, played softly. Turn up Mechanics until you hear the player." }, { "Piano in a full mix", "Cut Through the Band, and an EQ that takes out everything below 150 Hz." }, { "An old film", "Old Parlour with Emberbite after it." } },
        { { "kind", "Which piano you play." }, { "touch", "How easily it gets loud. 50 % is as your keyboard sends it; more suits a heavy keyboard or a soft player." }, { "felt", "Lays felt between the hammers and the strings: darker and softer." }, { "r", "How long a note takes to fade after you let go." }, { "tune", "Tunes the whole piano." },
          { "warm", "More or less low end." }, { "bright", "More or less treble." }, { "width", "From the middle, 0 %, to very wide." }, { "reso", "How much the other strings answer while the sustain pedal is down. Not for the electric piano." }, { "mech", "The sounds of the keys as they come up, and of the pedal. Not for the electric piano." },
          { "drv", "Electric piano: how hard its amplifier is pushed." }, { "trem", "Electric piano: moves the sound from side to side." }, { "rate", "How fast the tremolo moves." }, { "room", "How much of the room you hear." }, { "size", "From a parlour to a concert hall. You hear it once Room is up." }, { "gain", "Output level." } } } },

    { "celtic", {
        "Folk instruments for quiet intros, big choruses and folk metal: harp, fiddle, two whistles, flute, pipes, dulcimer, zither and frame drum, all recorded. The pipes' own drones and a mist of strings follow what you play.",
        { "Choose an instrument at the top and play the keys, or use a MIDI clip.", "Play the instrument in the picture with the mouse: sweep across the strings of the harp or zither, click the strings of the fiddle or dulcimer, the holes of the whistles and pipes, the keys of the flute, or the drums. Harp and zither are tuned to the major scale of Drone Key. Notes from your keyboard or a clip shake the strings and show the fingering.", "Fiddle, whistles, flute and pipes hold a note for as long as you do and play one at a time. Overlap two notes to join them, and use Slide to glide between them.", "Ornament adds the quick grace notes that make a melody sound Irish or Scottish, so you only write the main notes.", "Build the background with Drone (set its key to the key of the song), Mist, and a large Room Size.",
          "The frame drum has a large and a small drum in every octave. Large: C open, D damped, E with the hand. Small: F and G open, A damped, A# with the hand. Higher octaves are tuned higher.", "Riffs has reels, jigs, airs and drum rhythms. Choose your Key, click one to hear it, then press Add to Track." },
        { { "A quiet intro before a heavy riff", "Before the Breakdown on long, low notes, with Drone Key on the lowest note of the riff. Cut everything at once when the guitars come in." }, { "Folk metal", "Village Reel or Clan Gathering doubling the guitar melody an octave higher. Roll off below 200 Hz with an EQ, so it leaves the guitars alone." }, { "Marching", "War Council under the drum kit, on the first beat of every bar." }, { "Film-like background", "Harp in the Mist with slow broken chords." } },
        { { "kind", "What you play." }, { "orn", "Grace notes played for you. Cut: one quick note from above. Double Cut: two. Roll: one from above and one from below, within a long note." }, { "a", "How slowly a note begins." }, { "r", "How long a note rings after you let go." }, { "gl", "Notes slide into each other over this time." }, { "vib", "Vibrato, coming in shortly after the note begins. The modulation wheel adds more." },
          { "air", "Breath or bow noise in fiddle, winds and pipes." }, { "tune", "Tunes everything, also the drone. On the frame drum, lower sounds bigger." }, { "mono", "For fiddle, winds and pipes: a new note ends the one before. Switch it off for chords." }, { "warm", "More or less low end." }, { "bright", "More or less treble." }, { "drone", "Low pipes that hold one note for as long as you play." }, { "key", "The note of the drone." }, { "fifth", "Adds the fifth to the drone. It fits both major and minor." },
          { "mist", "String sections that grow softly behind your notes and fade slowly." }, { "room", "How much of the room you hear." }, { "size", "From a small tavern to a wide valley. You hear it once Room is up." }, { "gain", "Output level." } } } },

    { "soundscape", {
        "Whole landscapes for film-like intros, interludes and backgrounds. Hold a chord and a world plays it: string sections, voices, horns, a deep drone, a harp, a far melody, bells, war drums and the weather. Everything that moves follows your chords and the tempo of the song.",
        { "Choose a world at the top, or a preset, and hold a chord. A single key works too: One Key Plays decides which chord it stands for.", "Drag the light in the picture. Up is more power: brighter strings, horns, harder drums. Right is more movement: more harp, melody and bells.", "Drag a layer along the bottom left or right to change how loud it is, and double-click it to mute it. The small mark in the middle is how the world has it.",
          "Where you play decides who plays. Around the middle of the keyboard (C3 to B4) you hear the whole world. Each octave lower is darker and heavier: basses, men and more war drums. Each octave higher is lighter: high voices, harp, bells and thin strings.", "Change the chord and the parts move to the new one by themselves. The melody only uses notes that fit the chord, so it cannot play a wrong one.", "Journeys opens ready-made chord progressions. Choose your Key, click one to hear it, then press Add to Track.", "Record or draw automation for Intensity to let a scene grow over a whole verse." },
        { { "An intro before a heavy riff", "Breakdown from Beyond, with the lowest note of the riff held for four bars and Intensity rising. Cut it at once when the guitars come in." }, { "A quiet bridge", "First Light or Frozen Water, with War Drums at 0 and one chord every two bars." }, { "A battle", "Shield Wall with short, low chords. Put Thunderhide on its own track above it." },
          { "Your own melody on top", "Set Melody to 0 and play Feywind on another track." }, { "Under a full mix", "Lower Depths and Distance, and cut below 150 Hz with an EQ, so that bass and kick keep their room." } },
        { { "world", "The place, and with it what every layer plays and which weather you hear." }, { "one", "The chord a single key stands for. Open Chord leaves out the third, so it fits both major and minor." }, { "range", "Follows the Keys: low keys sound deep and heavy, high keys light and far above. The lowest octave, C-1, is only the ground: one deep note, men in unison and a great bell, without the harp. Whole World: every octave plays everything, and only the strings follow your keys. Songs from version 0.7.0 are set to this." }, { "pace", "How fast harp, melody and drums move against the tempo of the song. Slow suits fast metal songs." }, { "lead", "Which instrument plays the far melody." }, { "int", "How powerful the scene is. The modulation wheel adds more." }, { "mot", "How much moves: harp, melody, bells, and how far the strings swell." },
          { "a", "How slowly strings, voices and horns come in." }, { "r", "How long everything takes to fade after the last key." }, { "str", "Violins, violas and cellos on your chord." }, { "voc", "Recorded men in three parts, with calculated high voices above them, from a soft oo to an open ah." }, { "horn", "French horns. They only join in when Intensity is above about 10 %." }, { "deep", "Double basses on the root of your chord, with a low drone under them." }, { "harp", "Harp figures over the notes of the chord." }, { "mel", "Short phrases from far away, with rests between them." },
          { "bell", "Chimes, bowed metal or glass, whichever the world uses." }, { "drum", "Large low drums. In worlds without drums, turn this above 100 % to add them." }, { "nat", "Wind, waves, rain, fire or thunder, whichever the world has." }, { "dist", "From close by to far across the valley." }, { "warm", "More or less low end." }, { "bright", "More or less treble." }, { "tune", "Tunes everything except the weather." }, { "gain", "Output level." } } } },

    { "amp", {
        "A guitar and bass rig: gate and boost pedals, six amps, captures of real ones, a cabinet and a microphone. Record the guitar straight into your interface and shape the sound here, before or after recording.",
        { "Plug the guitar into an input switched to instrument (often marked Hi-Z or INST), set the level so that hard playing stays out of the red, and add Ironmaw to the track. To hear it while you play, switch on the track's monitoring and use a small buffer size.",
          "Choose an amp at the top, then a cabinet.", "Click the pedals to switch them on. Drag them right or up for more, left or down for less.", "Drag the microphone across the speaker: the middle is bright, the edge is dark. Down is further away.",
          "To use your own cabinet recording (an impulse response, or IR), drop the file on the window.",
          "To play a capture of a real amp or pedal, made with Neural Amp Modeler, choose Capture at the top and click the amp, or drop the .nam file on the window. Players share many of them online; check what each one's licence allows." },
        { { "Metalcore and modern metal rhythm", "Modern Metal, Boost on with Drive near 0, Gate on, Modern 4x12. Use less Gain than you think: 4 to 5 is tighter than 8. Record the part twice and pan the takes left and right." },
          { "Thrash", "High Gain, Boost and Gate on, Middle around 3, Vintage 4x12." }, { "Classic and hard rock", "Classic Rock with Gain 5 to 6 and Middle 6. No pedals." }, { "Doom", "Classic Rock with everything up, and the Boost's Drive near 9." },
          { "A capture of a real amp", "Leave Bass, Middle, Treble and Presence at 5 to hear it as it was made. If it was recorded with its cabinet, set Cabinet to None; Aerion does so itself when the file says it." },
          { "Bass", "The Bass amp with Bass 8x10. For grind, turn Gain up to 7 and blend in a clean track." } },
        { { "gon", "Silences the hiss when you stop playing." }, { "gthr", "How quiet it must be before the gate closes. Higher is tighter." }, { "bon", "Pushes the amp and removes low rumble before it, which makes palm mutes tight." }, { "bdrv", "The pedal's own distortion. Keep it low for metal." },
          { "btone", "How bright the boost is." }, { "blev", "How hard the boost pushes the amp." }, { "model", "The kind of amp, from clean to very distorted, one for bass, and Capture, which plays a .nam file of a real amp." }, { "gain", "How distorted the amp is. For a Capture: how hard it is driven, unchanged at 5." }, { "bass", "Low end. Too much makes fast riffs muddy." },
          { "mid", "Middle. Low is scooped and hollow; high cuts through a band." }, { "treb", "Treble: brightness and pick attack." }, { "pres", "The very top: bite and air." }, { "depth", "Thump in the low end of palm mutes." }, { "vol", "Output level. It does not change the distortion." },
          { "cab", "The speaker cabinet. Your Own uses an impulse response file; None is for plugins that bring their own cabinet." }, { "mic", "From the speaker's middle (bright) to its edge (dark)." }, { "dist", "How far the microphone is from the speaker. Further is thinner and more open." }, { "room", "How much of the room you hear." } } } },

    { "tuner", {
        "Shows which note a string plays and how far it is out of tune, for guitar and bass, with drop tunings.",
        { "Put it first on the track, before any amp.", "Choose your tuning. The strings show at the bottom.", "Play one string at a time. Tune until the needle is in the middle and turns green.", "Switch Mute on to tune in silence." },
        { { "Low tunings", "Pluck softly near the 12th fret and let the note ring for a second: hard picking makes a low string start sharp." } },
        { { "tun", "The strings to tune to. Any Note works for every instrument." }, { "a4", "The pitch of A4. 440 Hz unless the band agrees on something else." }, { "mute", "Silences the track while you tune." } } } }
    };
    return all;
}

const Help& helpFor (const juce::String& deviceId)
{
    static const Help none {};
    const auto found = pages().find (deviceId);
    return found != pages().end() ? found->second : none;
}

juce::String helpFor (const juce::String& deviceId, const juce::String& parameterId)
{
    auto& page = helpFor (deviceId);
    for (auto& c : page.controls)
        if (parameterId == c.title) return c.text;
    for (auto& c : page.controls)
        if (c.title[0] == '*' && parameterId.endsWith (c.title + 1)) return c.text;
    return {};
}
}
