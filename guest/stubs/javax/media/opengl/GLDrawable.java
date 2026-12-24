// only what guest/emu compiles against; the real one is in the unit
package javax.media.opengl;
public interface GLDrawable { GLContext createContext(GLContext s); void setRealized(boolean b); void setSize(int w, int h); int getWidth(); int getHeight(); void swapBuffers(); GLCapabilities getChosenGLCapabilities(); GLContext getContext(); }
