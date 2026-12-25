// only what guest/emu compiles against; the real one is in the unit
package org.osgi.framework;
public interface BundleContext { ServiceRegistration registerService(String n, Object o, java.util.Dictionary p); ServiceReference getServiceReference(String n); ServiceReference[] getServiceReferences(String n, String filter) throws InvalidSyntaxException; Object getService(ServiceReference r); }
