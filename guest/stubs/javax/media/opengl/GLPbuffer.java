// only what guest/emu compiles against; the real one is in the unit
package javax.media.opengl;
public interface GLPbuffer extends GLDrawable { void bindTexture(); void releaseTexture(); void destroy(); int getFloatingPointMode(); }
