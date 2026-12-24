// only what guest/emu compiles against; the real one is in the unit
package org.osgi.framework;
public interface ServiceReference { Object getProperty(String n); }
