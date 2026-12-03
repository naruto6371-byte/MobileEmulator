package com.genymobile.scrcpy.video;

/** Conservative sender-backpressure heuristic, not a network bandwidth or latency estimator. */
final class AdaptiveBitrate {
    private static final long SECOND = 1_000_000_000L;
    private static final long SLOW_WRITE = 20_000_000L;
    private static final long BUSY_WRITE = 100_000_000L;

    private final int ceiling;
    private final int floor;
    private int current;
    private boolean started;
    private long windowStart;
    private int packets;
    private int slowPackets;
    private long writeTime;
    private long bytes;
    private int badWindows;
    private int goodWindows;

    AdaptiveBitrate(int initial, int ceiling) {
        if (initial <= 0 || ceiling < initial) {
            throw new IllegalArgumentException("Invalid bitrate range");
        }
        this.current = initial;
        this.ceiling = ceiling;
        this.floor = Math.min(initial, Math.max(4_000_000, ceiling / 3));
    }

    /** Returns 0 unless a new bitrate should be requested. Timestamps are monotonic. */
    int observe(long now, long duration, int size) {
        if (!started) {
            started = true;
            windowStart = now;
        }
        ++packets;
        if (duration >= SLOW_WRITE) {
            ++slowPackets;
        }
        writeTime += Math.max(0, duration);
        bytes += size;

        long elapsed = now - windowStart;
        if (elapsed < SECOND) {
            return 0;
        }

        // Sparse/idle capture or an isolated large keyframe is not proof of congestion or spare bandwidth.
        boolean congested = slowPackets >= 3 && writeTime >= BUSY_WRITE;
        boolean healthy = elapsed < 2 * SECOND && packets >= 15 && bytes >= 128_000
                && slowPackets == 0 && writeTime < BUSY_WRITE;
        if (congested) {
            ++badWindows;
            goodWindows = 0;
        } else if (healthy) {
            badWindows = 0;
            ++goodWindows;
        } else {
            badWindows = 0;
            goodWindows = 0;
        }

        windowStart = now;
        packets = 0;
        slowPackets = 0;
        writeTime = 0;
        bytes = 0;

        int target = current;
        if (badWindows >= 2) {
            target = Math.max(floor, (int) (current * 3L / 4));
            badWindows = 0;
        } else if (goodWindows >= 12) {
            target = (int) Math.min(ceiling, current + 1_000_000L);
            goodWindows = 0;
        }
        if (target == current) {
            return 0;
        }
        current = target;
        return target;
    }
}
