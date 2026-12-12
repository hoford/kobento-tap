/*
 * A RemoteContext with no platform behind it, after androidx's
 * remote-core/src/test/.../testing/HeadlessRemoteContext.java (Apache License 2.0): floats,
 * integers, text and the object table are real (held in remote-core's state, so host
 * overrides survive the document's reloads); drawing, sound and haptics are no-ops.
 */
package dev.kobento.tap.rc;

import androidx.compose.remote.core.RemoteContext;
import androidx.compose.remote.core.VariableSupport;
import androidx.compose.remote.core.operations.FloatExpression;
import androidx.compose.remote.core.operations.ShaderData;
import androidx.compose.remote.core.operations.utilities.ArrayAccess;
import androidx.compose.remote.core.operations.utilities.DataMap;

import java.util.ArrayList;
import java.util.HashMap;

final class HeadlessContext extends RemoteContext {
    private final HashMap<Integer, Object> objects = new HashMap<>();
    private final HashMap<Integer, Integer> colors = new HashMap<>();
    private final HashMap<Integer, float[]> paths = new HashMap<>();
    // Floats, integers and text live in remote-core's own state, which keeps a host override
    // over the document's reloads; a text override is remembered so a reload cannot undo it.
    private final java.util.HashSet<Integer> overriddenTexts = new java.util.HashSet<>();
    private final ArrayList<VariableSupport> listeners = new ArrayList<>();

    @Override public void loadPathData(int id, int winding, float[] path) { paths.put(id, path); mRemoteComposeState.putPathData(id, path); }
    @Override public float[] getPathData(int id) { float[] p = paths.get(id); return p != null ? p : mRemoteComposeState.getPathData(id); }
    @Override public void loadVariableName(String varName, int varId, int varType) {}
    @Override public void loadColor(int id, int color) { colors.put(id, color); mRemoteComposeState.cacheData(id, (Object) color); }
    @Override public int getColor(int id) { Integer c = colors.get(id); return c != null ? c : mRemoteComposeState.getColor(id); }
    @Override public void setNamedColorOverride(String n, int c) {}
    @Override public void setNamedStringOverride(String n, String v) {}
    @Override public void clearNamedStringOverride(String n) {}
    @Override public void setNamedBooleanOverride(String n, boolean v) {}
    @Override public void clearNamedBooleanOverride(String n) {}
    @Override public void setNamedIntegerOverride(String n, int v) {}
    @Override public void clearNamedIntegerOverride(String n) {}
    @Override public void setNamedFloatOverride(String n, float v) {}
    @Override public void clearNamedFloatOverride(String n) {}
    @Override public void setNamedLong(String n, long v) {}
    @Override public void setNamedDataOverride(String n, Object v) {}
    @Override public void clearNamedDataOverride(String n) {}
    @Override public void addCollection(int id, ArrayAccess c) { mRemoteComposeState.addCollection(id, c); }
    @Override public void putDataMap(int id, DataMap m) { mRemoteComposeState.putDataMap(id, m); }
    @Override public DataMap getDataMap(int id) { return mRemoteComposeState.getDataMap(id); }
    @Override public void runAction(int id, String metadata) {}
    @Override public void runNamedAction(int textId, Object value) {}
    @Override public void putObject(int key, Object command) { objects.put(key, command); }
    @Override public Object getObject(int key) { return objects.get(key); }
    @Override public void hapticEffect(int type) {}
    @Override public void loadSound(int soundId, byte[] data) {}
    @Override public void playSound(int soundId) {}
    @Override public void loadBitmap(int id, short encoding, short type, int w, int h, byte[] map) {}
    @Override public void loadText(int id, String text) { if (!overriddenTexts.contains(id)) mRemoteComposeState.cacheData(id, text); }
    @Override public String getText(int id) {
        Object c = mRemoteComposeState.getFromId(id);
        return c instanceof String ? (String) c : null;
    }
    @Override public void loadFloat(int id, float v) { mRemoteComposeState.updateFloat(id, v); }
    @Override public void overrideFloat(int id, float v) { mRemoteComposeState.overrideFloat(id, v); }
    @Override public void loadInteger(int id, int v) { mRemoteComposeState.updateInteger(id, v); }
    @Override public void overrideInteger(int id, int v) { mRemoteComposeState.overrideInteger(id, v); }
    @Override public void overrideText(int id, int valueId) { String t = getText(valueId); if (t != null) overrideText(id, t); }
    void overrideText(int id, String text) { overriddenTexts.add(id); mRemoteComposeState.overrideData(id, text); }
    @Override public void loadAnimatedFloat(int id, FloatExpression f) { mRemoteComposeState.cacheData(id, f); f.updateVariables(this); }
    @Override public void loadShader(int id, ShaderData value) {}
    @Override public float getFloat(int id) { return mRemoteComposeState.getFloat(id); }
    @Override public int getInteger(int id) { return mRemoteComposeState.getInteger(id); }
    @Override public long getLong(int id) { return 0L; }
    @Override public void listensTo(int id, VariableSupport v) {
        mRemoteComposeState.listenToVar(id, v);
        if (!listeners.contains(v)) listeners.add(v);
    }
    @Override public int updateOps() {
        for (int i = 0; i < listeners.size(); i++) listeners.get(i).updateVariables(this);
        return listeners.size();
    }
    @Override public ShaderData getShader(int id) { return null; }
    @Override public void addClickArea(int id, int cd, float l, float t, float r, float b, int metadataId) {}
}
