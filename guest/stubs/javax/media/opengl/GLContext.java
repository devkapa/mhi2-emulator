// only what guest/emu compiles against; the real one is in the unit
package javax.media.opengl;
public abstract class GLContext { public static final int CONTEXT_CURRENT = 1; protected static void setCurrent(GLContext c) { } public abstract GLDrawable getGLDrawable(); public abstract int makeCurrent(); public abstract void release(); public abstract void copy(GLContext c, int m); public abstract void destroy(); public abstract boolean isSynchronized(); public abstract void setSynchronized(boolean b); public abstract GL getGL(); public abstract void setGL(GL g); }
