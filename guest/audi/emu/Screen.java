package emu;

/** Audi's HMI draws through fi.hybrid.hwg, not through the OpenGL bundle of the VW HMI; so far only the flag Car asks for. */
final class Screen { static volatile boolean drawn = true; }
