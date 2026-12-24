// only what guest/emu compiles against; the real one is in the unit
package org.osgi.framework;
public interface BundleActivator { void start(BundleContext c) throws Exception; void stop(BundleContext c) throws Exception; }
