package com.genymobile.scrcpy.video;

import org.junit.Test;

public class AdaptiveBitrateTest {
    private static final long STEP = 50_000_000L;
    private static final long FAST = 1_000_000L;
    private static final long SLOW = 30_000_000L;

    private static final class Simulation {
        final AdaptiveBitrate bitrate = new AdaptiveBitrate(12_000_000, 16_000_000);
        long now;
        int current = 12_000_000;

        Simulation() {
            send(FAST, 20_000, 0);
        }

        void send(long duration, int bytes, long delta) {
            now += delta;
            int next = bitrate.observe(now, duration, bytes);
            if (next != 0) {
                current = next;
            }
        }

        void seconds(int seconds, long duration) {
            for (int i = 0; i < seconds * 20; ++i) {
                send(duration, 20_000, STEP);
            }
        }
    }

    private static void equal(int expected, int actual) {
        if (expected != actual) {
            throw new AssertionError("Expected " + expected + ", got " + actual);
        }
    }

    @Test
    public void repeatedBackpressureLowersBitrate() {
        Simulation s = new Simulation();
        s.seconds(1, SLOW);
        equal(12_000_000, s.current);
        s.seconds(1, SLOW);
        equal(9_000_000, s.current);
        s.seconds(20, SLOW);
        equal(5_333_333, s.current);
    }

    @Test
    public void recoveryIsSlowAndBounded() {
        Simulation s = new Simulation();
        s.seconds(2, SLOW);
        s.seconds(11, FAST);
        equal(9_000_000, s.current);
        s.seconds(1, FAST);
        equal(10_000_000, s.current);
        s.seconds(100, FAST);
        equal(16_000_000, s.current);
    }

    @Test
    public void isolatedSpikesDoNotReduceBitrate() {
        Simulation s = new Simulation();
        for (int i = 0; i < 10; ++i) {
            s.send(120_000_000L, 300_000, STEP);
            for (int j = 0; j < 19; ++j) {
                s.send(FAST, 20_000, STEP);
            }
        }
        equal(12_000_000, s.current);
    }

    @Test
    public void idleCaptureDoesNotIncreaseBitrate() {
        Simulation s = new Simulation();
        for (int i = 0; i < 30; ++i) {
            s.send(FAST, 100, 1_000_000_000L);
        }
        equal(12_000_000, s.current);
    }

    @Test
    public void nonconsecutiveCongestionDoesNotReduceBitrate() {
        Simulation s = new Simulation();
        for (int i = 0; i < 8; ++i) {
            s.seconds(1, SLOW);
            s.seconds(1, FAST);
        }
        equal(12_000_000, s.current);
    }
}
