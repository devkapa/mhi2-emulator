// only what guest/emu compiles against; the real one is in the unit
package org.dsi.ifc.base;
public interface ServiceAdmin { boolean startService(String name, int instance); boolean stopService(String name, int instance); }
