package emu;
import java.util.*; import java.util.zip.*;
/** Loads, links and initialises every class of a jar on the unit's own J9 and reports what fails. */
public class LoadAll {
  public static void main(String[] a) throws Exception {
    System.out.println("VM " + System.getProperty("java.vm.name") + " " + System.getProperty("java.vm.version") + " " + System.getProperty("java.version"));
    ZipFile z = new ZipFile(a[0]); int ok = 0, bad = 0, init = 0;
    for (Enumeration e = z.entries(); e.hasMoreElements();) { String n = ((ZipEntry) e.nextElement()).getName(); if (!n.endsWith(".class")) continue; n = n.substring(0, n.length() - 6).replace('/', '.');
      try { Class c = Class.forName(n, false, LoadAll.class.getClassLoader()); c.getDeclaredMethods(); c.getDeclaredFields(); c.getDeclaredConstructors(); c.getInterfaces(); ok++;
        try { Class.forName(n); init++; } catch (Throwable t) { System.out.println("INIT " + n + ": " + t); } }
      catch (Throwable t) { bad++; System.out.println("FAIL " + n + ": " + t); } }
    System.out.println("LOADALL ok " + ok + " initialised " + init + " failed " + bad); }
}
