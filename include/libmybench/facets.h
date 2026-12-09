/* SPDX-License-Identifier: MPL-2.0
 * SPDX-FileCopyrightText: 2026 Martin Dolez
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy
 * of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/*
 * Capability facets: the vtables lmb_device_facet returns. A device has the facets its hardware
 * has, and an instrument asks for the ones it needs.
 *
 * Shape of a facet:
 *   - It starts with abi_version, size (sizeof the struct as the driver was built) and self.
 *     Call every function with self as its first argument: f->start(f->self).
 *   - Functions may be added at the end of a vtable in later releases. Check LMB_HAS(f, member)
 *     before calling a member that is newer than your oldest supported release; a driver also
 *     leaves a member NULL for what the hardware cannot do (LMB_HAS is then false).
 *   - Every function returns an lmb_status. Reads return LMB_OK with *got = 0 after a timeout.
 *   - Quantities are SI doubles (volts, amperes, hertz, seconds). Time is never a clock: streams
 *     give sample indexes on the device's timeline, and time is index / sample_rate_hz.
 *   - Info structs are filled by the facet: set `size` to sizeof before the call.
 *
 * Implemented in this repository: PowerSupply, CurrentStream, LogicInput (the PPK2 driver) and
 * SimControl (simulated devices). AnalogInput, AnalogOutput, DigitalIO, Counter, FrequencyOutput,
 * Dmm and Maintenance were shaped for the NI myDAQ and are implemented by its driver, mybench-ni
 * (a plugin, see plugin.h). Facet shapes may still change before 1.0 (with a new LMB_ABI_VERSION).
 */
#ifndef LIBMYBENCH_FACETS_H
#define LIBMYBENCH_FACETS_H

#include "libmybench/device.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Initializer of an info or state struct the facet fills: sets `size`, zeroes the rest
 *  (lmb_stream_info si = LMB_SIZED(lmb_stream_info);). Designated, so it is warning-free. */
#define LMB_SIZED(type) {.size = sizeof(type)}

/** True when vtable f is large enough to contain member and the driver set it. */
#define LMB_HAS(f, member) \
    ((f) && (size_t)((const char *)&(f)->member - (const char *)(f)) + sizeof((f)->member) <= (f)->size && (f)->member)

/* ------------------------------------------------------------------------------------------ */
/* PowerSupply: the device powers the DUT, or only measures                                    */

typedef enum lmb_supply_mode {
    LMB_SUPPLY_NONE = 0,     /**< not chosen yet */
    LMB_SUPPLY_EXTERNAL = 1, /**< the DUT has its own supply; the device only measures (PPK2 ammeter mode) */
    LMB_SUPPLY_INTERNAL = 2  /**< the device sources voltage_v to the DUT (PPK2 source mode) */
} lmb_supply_mode;

typedef struct lmb_power_supply_info {
    uint32_t size;
    uint32_t modes;    /**< bit (1u << lmb_supply_mode) for every mode available */
    double min_v;      /**< internal supply range, 0 when there is none */
    double max_v;
    double step_v;     /**< 0: continuous or unknown */
    uint32_t reserved[4];
} lmb_power_supply_info;

typedef struct lmb_power_supply_state {
    uint32_t size;
    int32_t mode;      /**< lmb_supply_mode */
    double voltage_v;  /**< the setting, NAN before one was set */
    int32_t output_on; /**< the DUT is connected to the supply (or, in external mode, to the measurement path) */
    uint32_t reserved[4];
} lmb_power_supply_state;

typedef struct lmb_power_supply {
    uint32_t abi_version;
    uint32_t size;
    void *self;
    int (*get_info)(void *self, lmb_power_supply_info *out);
    /** Choose the mode. The output is switched off first (a mode change never happens with the DUT
     *  connected). LMB_ERR_STATE while a stream is running. */
    int (*set_mode)(void *self, lmb_supply_mode mode);
    /** Set the voltage; *applied (may be NULL) gets the value after clamping to the range and the
     *  driver's cap. In external mode it still matters: some devices need it for their current
     *  calculation. LMB_ERR_STATE while a stream is running. */
    int (*set_voltage)(void *self, double volts, double *applied);
    /** Connect (on != 0) or disconnect the DUT. LMB_ERR_STATE when mode or voltage are not set yet. */
    int (*set_output)(void *self, int on);
    int (*get_state)(void *self, lmb_power_supply_state *out);
} lmb_power_supply;

/* ------------------------------------------------------------------------------------------ */
/* Streams: CurrentStream and LogicInput                                                       */
/*
 * Current flows only while the DUT is connected: on a PPK2 the current stream reads (close to)
 * zero until the PowerSupply output ("DUT power") is switched on, in ammeter mode as well as in
 * source mode. Start the stream first if you like, but switch the output on to measure anything.
 *
 * Lost samples: `lost` on a flagged sample is only a lower bound (the PPK2's sequence number is 6
 * bits, so a loss of a multiple of 64 samples goes unseen). The timeline index of every sample
 * is exact, so the true number lost between two reads is the jump in first_index (and in the
 * indexes inside a read, which account for the lost samples that were seen).
 *
 * A device that samples several things at once (the PPK2 samples current and eight logic lines
 * in the same 32-bit word) has one acquisition and one timeline. Each stream facet has its own
 * start, stop and read position: starting a second facet joins the running acquisition, and
 * samples carry their index on the shared timeline so readers can be aligned. The acquisition
 * stops when the last facet stops. Index 0 is the first sample after the acquisition started.
 */

#define LMB_SAMPLE_GAP 0x1u     /**< samples were lost right before this one (see `lost`) */
#define LMB_SAMPLE_INVALID 0x2u /**< the value is not valid (current_a is NAN, e.g. an invalid range) */

/** One current sample. Frozen layout (arrays of it cross the ABI). */
typedef struct lmb_current_sample {
    double current_a;
    uint32_t flags;   /**< LMB_SAMPLE_* */
    uint32_t lost;    /**< with LMB_SAMPLE_GAP: samples lost before this one. A LOWER BOUND, saturating: use the
                           index jumps of read() (first_index) for the true count. */
} lmb_current_sample;

/** One snapshot of the logic lines. Frozen layout. */
typedef struct lmb_logic_sample {
    uint32_t levels;  /**< bit n = line n high */
    uint32_t flags;   /**< LMB_SAMPLE_* */
    uint32_t lost;
    uint32_t reserved;
} lmb_logic_sample;

typedef struct lmb_stream_stats {
    uint32_t size;
    uint32_t reserved0;
    uint64_t delivered; /**< samples handed to the reader since start */
    uint64_t gaps;      /**< LMB_SAMPLE_GAP events */
    uint64_t lost;      /**< samples known lost: on the wire, or dropped because the reader fell behind */
    uint64_t reserved[4];
} lmb_stream_stats;

typedef struct lmb_stream_info {
    uint32_t size;
    uint32_t flags;           /**< LMB_STREAM_* */
    double sample_rate_hz;    /**< nominal */
    uint32_t lines;           /**< logic lines (LogicInput), 0 for a current stream */
    uint32_t reserved[5];
} lmb_stream_info;

#define LMB_STREAM_GAP_DETECTION 0x1u /**< the device can tell that samples were lost */

typedef struct lmb_current_stream {
    uint32_t abi_version;
    uint32_t size;
    void *self;
    int (*get_info)(void *self, lmb_stream_info *out);
    /** Start (or join) the acquisition. LMB_ERR_STATE if this facet is started already. */
    int (*start)(void *self);
    /** Leave the acquisition; it ends with the last facet. Idempotent. Pending samples are dropped. */
    int (*stop)(void *self);
    /**
     * Pull up to cap samples, waiting up to timeout_ms (0: don't wait) for the first one. *got is 0
     * after a timeout. *first_index (may be NULL) gets the timeline index of out[0]. Samples come in
     * order; when the reader falls behind by more than the library's buffer (about a second) the
     * oldest are dropped and the next sample carries LMB_SAMPLE_GAP. LMB_ERR_STATE if not started.
     */
    int (*read)(void *self, lmb_current_sample *out, size_t cap, int timeout_ms, size_t *got, uint64_t *first_index);
    int (*get_stats)(void *self, lmb_stream_stats *out);
} lmb_current_stream;

typedef struct lmb_logic_input {
    uint32_t abi_version;
    uint32_t size;
    void *self;
    int (*get_info)(void *self, lmb_stream_info *out);
    int (*start)(void *self);
    int (*stop)(void *self);
    int (*read)(void *self, lmb_logic_sample *out, size_t cap, int timeout_ms, size_t *got, uint64_t *first_index);
    int (*get_stats)(void *self, lmb_stream_stats *out);
} lmb_logic_input;

/* ------------------------------------------------------------------------------------------ */
/* Analog channels: shared by AnalogInput and AnalogOutput                                     */
/*
 * A device's analog inputs (or outputs) are numbered 0..channels-1. One configured acquisition
 * (or generation) at a time per facet: configure reserves it, release gives it back. Channels
 * of different `group`s cannot be in the same task (on the myDAQ, AI0/AI1 and the audio inputs
 * share the converters). Frames are interleaved by scan, in the order of the configured list.
 *
 * Threads: read/write/wait_done of a task are called from one thread; stop and get_state may be
 * called from another thread at the same time (stop wakes a blocked read, write or wait).
 */

#define LMB_ANALOG_MAX_CHANNELS 16
#define LMB_ANALOG_MAX_RANGES 8

#define LMB_CHANNEL_TIMED_ONLY 0x1u  /**< no on-demand read_static / write_static: needs a sample clock */
#define LMB_CHANNEL_AC_COUPLED 0x2u  /**< AC coupled (audio) */

typedef struct lmb_analog_channel_info {
    uint32_t size;
    uint32_t flags;           /**< LMB_CHANNEL_* */
    char name[32];            /**< "AI 0", "Audio In Left" */
    uint32_t group;           /**< channels of different groups cannot share a task */
    uint32_t range_count;
    double ranges_v[LMB_ANALOG_MAX_RANGES]; /**< symmetric full scales, +-ranges_v[i], largest first */
    uint32_t reserved[4];
} lmb_analog_channel_info;

typedef struct lmb_analog_info {
    uint32_t size;
    uint32_t channels;        /**< channel numbers are 0..channels-1 */
    uint32_t max_task_channels; /**< at most this many channels in one task */
    uint32_t reserved0;
    double max_rate_hz;       /**< per channel */
    double min_rate_hz;
    uint32_t reserved[4];
} lmb_analog_info;

/** State of the facet's task, for get_state. */
typedef struct lmb_analog_state {
    uint32_t size;
    int32_t configured;       /**< a task is configured (the facet is reserved) */
    int32_t running;          /**< acquiring / generating (finite input: until the last sample arrived) */
    int32_t error;            /**< what ended it, or LMB_OK: LMB_ERR_OVERFLOW, LMB_ERR_UNDERFLOW, LMB_ERR_DISCONNECTED */
    double rate_hz;           /**< actual rate per channel */
    double channel_skew_s;    /**< input: channel k of a scan is sampled k * skew after channel 0 (0: simultaneous) */
    uint64_t frames;          /**< input: frames readable now without waiting; output (streaming): frames writable now */
    uint64_t remaining;       /**< input, finite: frames still to read in this acquisition */
    uint64_t transferred;     /**< frames delivered to the reader (input) or sent to the device (output) since start */
    uint32_t reserved[6];
} lmb_analog_state;

/* ------------------------------------------------------------------------------------------ */
/* AnalogInput: voltage channels, hardware-timed or on demand                                  */

typedef struct lmb_analog_input_config {
    uint32_t size;
    uint32_t channel_count;   /**< 1..max_task_channels */
    uint32_t channels[LMB_ANALOG_MAX_CHANNELS]; /**< channel numbers, no duplicates; frames follow this order */
    double ranges_v[LMB_ANALOG_MAX_CHANNELS];   /**< full scale per listed channel; the nearest not smaller is used */
    double rate_hz;           /**< per channel; coerced, the result is returned by configure */
    int32_t continuous;       /**< 0: finite, `samples_per_channel` per start; 1: until stop */
    uint32_t reserved0;
    uint64_t samples_per_channel; /**< finite: exact count per start; continuous: a buffer hint (0: the driver's choice) */
    uint32_t reserved[4];
} lmb_analog_input_config;

typedef struct lmb_analog_input {
    uint32_t abi_version;
    uint32_t size;
    void *self;
    int (*get_info)(void *self, lmb_analog_info *out);
    int (*get_channel_info)(void *self, uint32_t channel, lmb_analog_channel_info *out);
    /** The per-channel rate configure would use for `channels` channels, without configuring. */
    int (*coerce_rate)(void *self, double rate_hz, uint32_t channels, double *actual_hz);
    /** Reserve the input and set up a task (replaces a configured, stopped one). *actual_rate_hz (may
     *  be NULL) gets the coerced rate. LMB_ERR_BUSY when another program or facet holds it,
     *  LMB_ERR_INVALID_ARG for channels that cannot go together or a bad rate or range. */
    int (*configure)(void *self, const lmb_analog_input_config *cfg, double *actual_rate_hz);
    /** Stop and free the task, giving the input back (on-demand reads work again). Idempotent. */
    int (*release)(void *self);
    /** Start (finite: a new block of samples_per_channel). LMB_ERR_STATE when not configured. */
    int (*start)(void *self);
    /** Stop; unread frames are dropped. Idempotent; may be called from another thread. */
    int (*stop)(void *self);
    /**
     * Pull up to cap_frames frames (one value per configured channel each, volts), waiting up to
     * timeout_ms (0: don't wait) for the first one; *got_frames is 0 after a timeout. A finite task
     * hands out at most `remaining`. LMB_ERR_OVERFLOW once continuous data was lost (what is still
     * there comes in *got_frames), LMB_ERR_STATE when no task runs and nothing is left to read.
     */
    int (*read)(void *self, double *out, size_t cap_frames, int timeout_ms, size_t *got_frames);
    /** One on-demand value, without a task. LMB_ERR_BUSY while a task holds the input,
     *  LMB_ERR_UNSUPPORTED for a LMB_CHANNEL_TIMED_ONLY channel. */
    int (*read_static)(void *self, uint32_t channel, double range_v, double *volts);
    int (*get_state)(void *self, lmb_analog_state *out);
} lmb_analog_input;

/* ------------------------------------------------------------------------------------------ */
/* AnalogOutput: voltage outputs, hardware-timed or static                                    */

typedef struct lmb_analog_output_config {
    uint32_t size;
    uint32_t channel_count;
    uint32_t channels[LMB_ANALOG_MAX_CHANNELS];
    double ranges_v[LMB_ANALOG_MAX_CHANNELS];
    double rate_hz;
    int32_t continuous;       /**< 0: finite (the buffer once); 1: until stop */
    int32_t regenerate;       /**< continuous: 1 repeats the buffer written before start; 0 streams (write while running) */
    uint64_t buffer_frames;   /**< streaming: host buffer (0: the driver's choice, about a second) */
    uint32_t reserved[4];
} lmb_analog_output_config;

typedef struct lmb_analog_output {
    uint32_t abi_version;
    uint32_t size;
    void *self;
    int (*get_info)(void *self, lmb_analog_info *out);
    int (*get_channel_info)(void *self, uint32_t channel, lmb_analog_channel_info *out);
    int (*coerce_rate)(void *self, double rate_hz, uint32_t channels, double *actual_hz);
    /** Reserve the output and set up a task; static writes to its channels are refused while it exists. */
    int (*configure)(void *self, const lmb_analog_output_config *cfg, double *actual_rate_hz);
    /** Stop and free the task; outputs keep their last value. Idempotent. */
    int (*release)(void *self);
    /**
     * Frames of interleaved volts. Finite or regenerated: before start, sets the buffer (replacing
     * the previous one); LMB_ERR_STATE while running. Streaming: appends, waiting up to timeout_ms
     * for room; *written_frames (may be NULL) gets how many were taken (fewer after a timeout).
     * LMB_ERR_UNDERFLOW once the output ran out of data.
     */
    int (*write)(void *self, const double *data, size_t frames, int timeout_ms, size_t *written_frames);
    int (*start)(void *self);
    int (*stop)(void *self);    /**< outputs keep their last value; may be called from another thread */
    /** Finite: wait until every frame was generated; *done is 0 after a timeout. */
    int (*wait_done)(void *self, int timeout_ms, int *done);
    /** Set one output now, without a task. LMB_ERR_BUSY while a task uses it. */
    int (*write_static)(void *self, uint32_t channel, double volts);
    int (*get_state)(void *self, lmb_analog_state *out);
} lmb_analog_output;

/* ------------------------------------------------------------------------------------------ */
/* DigitalIO: static digital lines with a direction each                                       */

typedef struct lmb_digital_io_info {
    uint32_t size;
    uint32_t lines;           /**< line numbers 0..lines-1, at most 32 */
    uint32_t input_only_mask; /**< lines that cannot be outputs (0: all can) */
    uint32_t reserved[5];
} lmb_digital_io_info;

typedef struct lmb_digital_io {
    uint32_t abi_version;
    uint32_t size;
    void *self;
    int (*get_info)(void *self, lmb_digital_io_info *out);
    /** Lines with a 1 in mask become outputs (output != 0) or inputs. LMB_ERR_BUSY when a line is
     *  used by another facet (a counter or frequency output on the same pin). */
    int (*set_direction)(void *self, uint32_t mask, int output);
    /** Bit n set: line n is an output. Devices that cannot report it give what was last set. */
    int (*get_direction)(void *self, uint32_t *outputs);
    /** Drive the output lines in mask to the bits of value (lines that are inputs latch it). */
    int (*write)(void *self, uint32_t value, uint32_t mask);
    /** Levels of all lines. */
    int (*read)(void *self, uint32_t *levels);
} lmb_digital_io;

/* ------------------------------------------------------------------------------------------ */
/* Counter: one counter/timer, used as an input (measure) or an output (pulse train)            */
/*
 * Configure one task at a time, either an input (configure_input) or a pulse train
 * (configure_pulse); release gives the counter and its pins back. The pins a task uses are in
 * lmb_counter_state.lines (bit n = line n of the device's DigitalIO), and the DigitalIO facet
 * refuses them with LMB_ERR_BUSY while the task exists. Values are in the measurement's unit:
 * edges, Hz, s, encoder distance (distance_per_pulse) or degrees.
 */

typedef enum lmb_counter_measurement {
    LMB_COUNTER_EDGES = 1,               /**< edge count (32 bits, wraps) */
    LMB_COUNTER_FREQUENCY = 2,           /**< Hz, from one period */
    LMB_COUNTER_PERIOD = 3,              /**< s */
    LMB_COUNTER_PULSE_WIDTH = 4,         /**< s: high time (rising), low time (falling) */
    LMB_COUNTER_SEMI_PERIOD = 5,         /**< s: time between consecutive edges of either polarity */
    LMB_COUNTER_TWO_EDGE_SEPARATION = 6, /**< s: first edge to second edge, on two inputs */
    LMB_COUNTER_LINEAR_ENCODER = 7,      /**< position, in distance_per_pulse units */
    LMB_COUNTER_ANGULAR_ENCODER = 8      /**< angle in degrees */
} lmb_counter_measurement;

typedef enum lmb_counter_direction {
    LMB_COUNT_UP = 0,
    LMB_COUNT_DOWN = 1,
    LMB_COUNT_EXTERNAL = 2               /**< a direction input decides */
} lmb_counter_direction;

typedef enum lmb_encoder_decoding {
    LMB_DECODE_X4 = 0,
    LMB_DECODE_X1 = 1,
    LMB_DECODE_X2 = 2,
    LMB_DECODE_TWO_PULSE = 3
} lmb_encoder_decoding;

/** What the counter can do beyond the measurement list (lmb_counter_info.options). */
#define LMB_COUNTER_OPT_FALLING_EDGE 0x1u       /**< `falling` on inputs */
#define LMB_COUNTER_OPT_COUNT_DOWN 0x2u
#define LMB_COUNTER_OPT_EXTERNAL_DIRECTION 0x4u
#define LMB_COUNTER_OPT_INITIAL_COUNT 0x8u
#define LMB_COUNTER_OPT_RESET_INPUT 0x10u       /**< `reset_input` (a pin that zeroes the count) */
#define LMB_COUNTER_OPT_BUFFERED 0x20u          /**< `buffered` inputs and read_buffered */
#define LMB_COUNTER_OPT_Z_INDEX 0x40u           /**< encoders: Z index (value 0) */
#define LMB_COUNTER_OPT_PULSE 0x100u            /**< pulse train output */
#define LMB_COUNTER_OPT_PULSE_IDLE_HIGH 0x200u
#define LMB_COUNTER_OPT_PULSE_INITIAL_DELAY 0x400u
#define LMB_COUNTER_OPT_PULSE_UPDATE 0x800u     /**< update_pulse while a continuous train runs */

typedef struct lmb_counter_info {
    uint32_t size;
    uint32_t measurements;   /**< bit (1u << lmb_counter_measurement) for each one available */
    uint32_t options;        /**< LMB_COUNTER_OPT_* */
    uint32_t reserved0;
    double timebase_hz;      /**< fastest internal timebase (pulse trains are timebase / whole ticks) */
    double max_initial_delay_s; /**< pulse trains: longest initial delay */
    uint32_t reserved[4];
} lmb_counter_info;

typedef struct lmb_counter_input_config {
    uint32_t size;
    int32_t measurement;     /**< lmb_counter_measurement */
    int32_t falling;         /**< count/measure falling edges; pulse width: the low time; two-edge: the first edge */
    int32_t second_falling;  /**< two-edge separation: the second edge */
    int32_t direction;       /**< edges: lmb_counter_direction */
    uint32_t initial_count;  /**< edges: first value (counting down: counts down from it) */
    int32_t reset_input;     /**< edges: the reset pin zeroes the count */
    int32_t decoding;        /**< encoders: lmb_encoder_decoding */
    int32_t z_index;         /**< encoders: the Z input resets the position to 0 */
    uint32_t pulses_per_revolution; /**< angular encoder */
    double distance_per_pulse;      /**< linear encoder (> 0) */
    double min_value, max_value;    /**< expected range of a time/frequency value (picks the timebase); 0, 0: the driver's choice */
    int32_t buffered;        /**< one value per measured period/pulse/edge, read with read_buffered */
    int32_t continuous;      /**< buffered: 0 finite (`samples`), 1 until stop */
    uint64_t samples;        /**< buffered: count (finite) or buffer hint */
    uint32_t reserved[4];
} lmb_counter_input_config;

typedef struct lmb_pulse_config {
    uint32_t size;
    int32_t idle_high;       /**< output level while idle and before the first pulse */
    double frequency_hz;
    double duty;             /**< 0 < duty < 1 */
    double initial_delay_s;  /**< before the first pulse */
    int32_t continuous;      /**< 0: `pulses` pulses, 1: until stop */
    uint32_t reserved0;
    uint64_t pulses;
    uint32_t reserved[4];
} lmb_pulse_config;

typedef struct lmb_counter_state {
    uint32_t size;
    int32_t configured;      /**< 0 none, 1 input, 2 pulse train */
    int32_t running;
    uint32_t lines;          /**< DigitalIO lines the task holds */
    double frequency_hz;     /**< pulse train: actual */
    double duty;             /**< pulse train: actual */
    uint32_t reserved[6];
} lmb_counter_state;

typedef struct lmb_counter {
    uint32_t abi_version;
    uint32_t size;
    void *self;
    int (*get_info)(void *self, lmb_counter_info *out);
    /** Reserve the counter for an input task (replaces a configured, stopped one). LMB_ERR_BUSY when
     *  a pin it needs is a DigitalIO output or held elsewhere, LMB_ERR_UNSUPPORTED for a measurement
     *  or option the device lacks (see get_info). */
    int (*configure_input)(void *self, const lmb_counter_input_config *cfg);
    /** Reserve it for a pulse train; *actual_hz and *actual_duty (may be NULL) get what the timebase allows. */
    int (*configure_pulse)(void *self, const lmb_pulse_config *cfg, double *actual_hz, double *actual_duty);
    /** What a pulse train of this frequency and duty would really be, without configuring anything. */
    int (*coerce_pulse)(void *self, double hz, double duty, double *actual_hz, double *actual_duty);
    /** Stop and free the task, giving the counter and its pins back. Idempotent. */
    int (*release)(void *self);
    int (*start)(void *self);
    int (*stop)(void *self);  /**< idempotent; may be called from another thread */
    /** Input, on demand: the latest value, waiting up to timeout_ms for a complete measurement
     *  (a frequency needs a whole period); *got is 0 after a timeout. */
    int (*read)(void *self, int timeout_ms, double *value, int *got);
    /** Input, buffered: up to cap values, waiting up to timeout_ms for the first. */
    int (*read_buffered)(void *self, double *out, size_t cap, int timeout_ms, size_t *got);
    /** Pulse train: change frequency and duty. A running continuous train switches at the next period
     *  (LMB_COUNTER_OPT_PULSE_UPDATE); otherwise the task is set up again. */
    int (*update_pulse)(void *self, double hz, double duty, double *actual_hz, double *actual_duty);
    /** Finite pulse train: wait for the last pulse; *done is 0 after a timeout. */
    int (*wait_done)(void *self, int timeout_ms, int *done);
    int (*get_state)(void *self, lmb_counter_state *out);
} lmb_counter;

/* ------------------------------------------------------------------------------------------ */
/* FrequencyOutput: a square wave from a divided timebase on one pin                           */

typedef struct lmb_frequency_output_info {
    uint32_t size;
    uint32_t line;           /**< the DigitalIO line it drives */
    double min_hz;
    double max_hz;
    uint32_t reserved[4];
} lmb_frequency_output_info;

typedef struct lmb_frequency_output {
    uint32_t abi_version;
    uint32_t size;
    void *self;
    int (*get_info)(void *self, lmb_frequency_output_info *out);
    /** The nearest frequency the device can make. */
    int (*coerce)(void *self, double hz, double *actual_hz);
    /** Start (or retune) the output, holding its pin. LMB_ERR_BUSY when the pin is used elsewhere. */
    int (*start)(void *self, double hz, double *actual_hz);
    /** Stop and give the pin back. Idempotent. */
    int (*stop)(void *self);
    int (*is_running)(void *self, int *running);
} lmb_frequency_output;

/* ------------------------------------------------------------------------------------------ */
/* Dmm: a multimeter, one reading at a time                                                    */

typedef enum lmb_dmm_function {
    LMB_DMM_DC_VOLTS = 1,
    LMB_DMM_AC_VOLTS = 2,    /**< RMS */
    LMB_DMM_DC_CURRENT = 3,
    LMB_DMM_AC_CURRENT = 4,  /**< RMS */
    LMB_DMM_RESISTANCE = 5,
    LMB_DMM_DIODE = 6,       /**< forward voltage */
    LMB_DMM_CONTINUITY = 7   /**< resistance; a beep is the application's business */
} lmb_dmm_function;

#define LMB_DMM_RANGE_UNSUPPORTED 0x1u /**< listed for completeness, this driver cannot measure it */

/** One range of a function. Frozen layout. */
typedef struct lmb_dmm_range {
    double full_scale;       /**< base units: V, A, ohm */
    double resolution;       /**< smallest step, base units (0: unknown) */
    char label[24];          /**< "20 V", "200 mA", "2 MΩ" (UTF-8) */
    uint32_t flags;          /**< LMB_DMM_RANGE_* */
    uint32_t reserved;
} lmb_dmm_range;

typedef struct lmb_dmm_info {
    uint32_t size;
    uint32_t functions;      /**< bit (1u << lmb_dmm_function) for each one available */
    uint32_t reserved[6];
} lmb_dmm_info;

typedef struct lmb_dmm_reading {
    uint32_t size;
    int32_t overload;        /**< 0, or -1 / +1: over range (the sign of the overload); value is then +-full scale */
    double value;            /**< base units; AC functions give RMS */
    uint32_t reserved[6];
} lmb_dmm_reading;

typedef struct lmb_dmm {
    uint32_t abi_version;
    uint32_t size;
    void *self;
    int (*get_info)(void *self, lmb_dmm_info *out);
    /** The ranges of a function, largest first: up to cap into out, *count gets the total. */
    int (*ranges)(void *self, int function, lmb_dmm_range *out, size_t cap, size_t *count);
    /**
     * One reading of `function` in the range with this full scale (as listed by ranges), waiting up to
     * timeout_ms; *got is 0 after a timeout. A meter takes its time: about 0.5 s per reading once the
     * function and range are set, a few seconds right after a change.
     */
    int (*read)(void *self, int function, double range, int timeout_ms, lmb_dmm_reading *out, int *got);
} lmb_dmm;

/* ------------------------------------------------------------------------------------------ */
/* Maintenance: reset, self-test, stored calibration, properties                               */

/** One line of device information (firmware, product), for display. Frozen layout. */
typedef struct lmb_property {
    char section[32];        /**< "Device", "Firmware", "Calibration" */
    char name[48];
    char value[128];
} lmb_property;

/** One self-test result. Frozen layout. */
typedef struct lmb_check {
    char name[48];           /**< "Communication", "Calibration memory" */
    int32_t ok;
    uint32_t reserved;
    char detail[200];        /**< what was measured, or why it failed */
} lmb_check;

/** One stored calibration constant (gain and offset of a range), for display. Frozen layout. */
typedef struct lmb_calibration_entry {
    char section[32];        /**< "Analog input", "Analog output", "Multimeter" */
    char name[32];           /**< "AI ±10 V", "DC V 20 V" */
    char formula[48];        /**< how gain and offset apply: "V = offset + gain × code" */
    double gain;
    double offset;
} lmb_calibration_entry;

typedef struct lmb_calibration_info {
    uint32_t size;
    int32_t available;       /**< 0: the device has no readable calibration */
    int64_t time_s;          /**< when it was calibrated (Unix time, UTC), 0 if unknown */
    int64_t dmm_time_s;      /**< the multimeter's own calibration time, 0 if none */
    int32_t checksums_ok;    /**< -1: not checked */
    int32_t backup_matches;  /**< -1: no backup copy */
    char note[64];           /**< free text stored with it */
    uint32_t reserved[4];
} lmb_calibration_info;

typedef struct lmb_maintenance {
    uint32_t abi_version;
    uint32_t size;
    void *self;
    /** Stop every task, re-initialise the device, outputs to their power-up values (it may take seconds). */
    int (*reset)(void *self);
    /** Read-only checks (it never writes the device or drives an output): up to cap into out, *count = total. */
    int (*self_test)(void *self, lmb_check *out, size_t cap, size_t *count);
    /** Device information for display: up to cap into out, *count = total. */
    int (*properties)(void *self, lmb_property *out, size_t cap, size_t *count);
    /** What the stored calibration says. Reading it never changes it; there is no writer. */
    int (*calibration)(void *self, lmb_calibration_info *info, lmb_calibration_entry *out, size_t cap, size_t *count);
} lmb_maintenance;

/* ------------------------------------------------------------------------------------------ */
/* SimControl: drives a simulated device, so an application and its tests need no family header */

/** What a simulator parameter holds (lmb_sim_parameter.kind). */
typedef enum lmb_sim_parameter_kind {
    LMB_SIM_NUMBER = 1, /**< a real number in `unit`, within [min, max] */
    LMB_SIM_BOOL = 2,   /**< 0 or 1 */
    LMB_SIM_CHOICE = 3, /**< an index into `choices` ("sine|square|triangle") */
    LMB_SIM_TEXT = 4,   /**< UTF-8 text (get_text / set_text) */
    LMB_SIM_ACTION = 5  /**< write-only: set_number runs it, the value is its argument */
} lmb_sim_parameter_kind;

#define LMB_SIM_READ_ONLY 0x1u /**< lmb_sim_parameter.flags: a reading, not a knob */

/** One knob of a simulator (frozen layout). */
typedef struct lmb_sim_parameter {
    char name[48];     /**< stable key, e.g. "ai0.signal.frequency" */
    char label[64];    /**< for a UI, e.g. "Frequency" */
    char group[32];    /**< for a UI, e.g. "AI 0 test signal" */
    char unit[16];     /**< "Hz", "V", "" */
    uint32_t kind;     /**< lmb_sim_parameter_kind */
    uint32_t flags;    /**< LMB_SIM_READ_ONLY */
    double min;        /**< NUMBER: range (min > max: unbounded) */
    double max;
    char choices[192]; /**< CHOICE: "|"-separated names */
    uint32_t reserved[4];
} lmb_sim_parameter;

typedef struct lmb_sim_control {
    uint32_t abi_version;
    uint32_t size;
    void *self;
    /** Constant current drawn by the simulated DUT, amperes (>= 0). Takes effect at once. */
    int (*set_load)(void *self, double amps);
    /** Lose n samples on the simulated wire: the stream reports a gap. */
    int (*drop)(void *self, uint64_t n);
    /** Pretend the unit was unplugged: every later call (and lmb_device_status) returns LMB_ERR_DISCONNECTED. */
    int (*disconnect)(void *self);
    /** Plug it back in: the same open device works again (a stream that was running must be restarted). */
    int (*reconnect)(void *self);
    /** A repeating load: peak_a for duty (0..1) of every period_s seconds of the stream's timeline,
     *  base_a for the rest. Replaces set_load until set_load is called again. */
    int (*set_load_pulses)(void *self, double base_a, double peak_a, double period_s, double duty);

    /* Named parameters (since 0.3.0; test with LMB_HAS): a simulator lists its own knobs (test
     * signals, readings, wiring, a manual clock for tests...) so an application can drive any of
     * them without family code. A name is lower-case words separated by dots ("ai0.signal.frequency").
     * Numbers are in the unit given; booleans are 0/1; a choice is the index into `choices`. */
    /** The parameters, in display order. Fills min(cap, total) entries; *count = total. */
    int (*parameters)(void *self, lmb_sim_parameter *out, size_t cap, size_t *count);
    /** Read a NUMBER, BOOL or CHOICE parameter. LMB_ERR_NOT_FOUND for an unknown name. */
    int (*get_number)(void *self, const char *name, double *value);
    /** Set a NUMBER, BOOL or CHOICE parameter, or run an ACTION (value: its argument). Out of range:
     *  LMB_ERR_INVALID_ARG; READ_ONLY: LMB_ERR_UNSUPPORTED. */
    int (*set_number)(void *self, const char *name, double value);
    /** Read a TEXT parameter (UTF-8, truncated to cap - 1 bytes; LMB_ERR_INVALID_ARG if it did not fit). */
    int (*get_text)(void *self, const char *name, char *out, size_t cap);
    /** Set a TEXT parameter. */
    int (*set_text)(void *self, const char *name, const char *value);
} lmb_sim_control;

/* ------------------------------------------------------------------------------------------ */
/* Typed lookups                                                                              */

#define LMB_FACET_GETTER_(fn, kind, type)                                                       \
    static inline int fn(lmb_device *dev, const type **out)                                    \
    {                                                                                           \
        const void *p = NULL;                                                                   \
        const int rc = lmb_device_facet(dev, (kind), &p);                                       \
        if (out)                                                                                \
            *out = (rc == LMB_OK) ? (const type *)p : NULL;                                     \
        return rc;                                                                              \
    }

LMB_FACET_GETTER_(lmb_device_power_supply, LMB_FACET_POWER_SUPPLY, lmb_power_supply)
LMB_FACET_GETTER_(lmb_device_current_stream, LMB_FACET_CURRENT_STREAM, lmb_current_stream)
LMB_FACET_GETTER_(lmb_device_logic_input, LMB_FACET_LOGIC_INPUT, lmb_logic_input)
LMB_FACET_GETTER_(lmb_device_analog_input, LMB_FACET_ANALOG_INPUT, lmb_analog_input)
LMB_FACET_GETTER_(lmb_device_analog_output, LMB_FACET_ANALOG_OUTPUT, lmb_analog_output)
LMB_FACET_GETTER_(lmb_device_digital_io, LMB_FACET_DIGITAL_IO, lmb_digital_io)
LMB_FACET_GETTER_(lmb_device_sim_control, LMB_FACET_SIM_CONTROL, lmb_sim_control)
LMB_FACET_GETTER_(lmb_device_counter, LMB_FACET_COUNTER, lmb_counter)
LMB_FACET_GETTER_(lmb_device_frequency_output, LMB_FACET_FREQUENCY_OUTPUT, lmb_frequency_output)
LMB_FACET_GETTER_(lmb_device_dmm, LMB_FACET_DMM, lmb_dmm)
LMB_FACET_GETTER_(lmb_device_maintenance, LMB_FACET_MAINTENANCE, lmb_maintenance)

#ifdef __cplusplus
}
#endif

#endif
