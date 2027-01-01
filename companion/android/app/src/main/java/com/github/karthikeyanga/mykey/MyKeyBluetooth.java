package com.github.karthikeyanga.mykey;

import android.Manifest;
import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.AlertDialog;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.BluetoothStatusCodes;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanFilter;
import android.bluetooth.le.ScanResult;
import android.bluetooth.le.ScanSettings;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelUuid;
import android.util.Base64;
import android.webkit.JavascriptInterface;
import android.webkit.WebView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.Collections;
import java.util.Map;
import java.util.UUID;

@SuppressLint("MissingPermission")
final class MyKeyBluetooth {
    private static final UUID SETTINGS = UUID.fromString("7fdc0001-9c13-49cf-8e97-a58d6434abfe");
    private static final int PERMISSION_REQUEST = 221;
    private static final int CONNECTION_TIMEOUT_MS = 16000;
    private static final int IO_TIMEOUT_MS = 10000;
    private static final int SCAN_MS = 4500;
    private static final int SETTINGS_MTU = 185;
    private static final String PAIR_HINT = "Pair MyKey in Android Bluetooth settings, then hold GPIO5 for five seconds and try again.";

    private final Activity activity;
    private final WebView webView;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final BluetoothAdapter adapter;
    private final Map<String, BluetoothDevice> found = new LinkedHashMap<>();

    private BluetoothDevice selected;
    private BluetoothLeScanner scanner;
    private AlertDialog picker;
    private BluetoothGatt gatt;
    private BluetoothGattService service;
    private int mtu = 23;
    private boolean discoveryStarted;
    private boolean waitingForPermissions;
    private boolean destroyed;
    private Pending pending;
    private Runnable timeout;

    private record Pending(int id, String operation, UUID uuid) {}

    MyKeyBluetooth(Activity activity, WebView webView) {
        this.activity = activity;
        this.webView = webView;
        BluetoothManager manager = activity.getSystemService(BluetoothManager.class);
        adapter = manager == null ? null : manager.getAdapter();
    }

    @JavascriptInterface
    public void request(int id, String operation, String uuid, String encoded) {
        main.post(() -> {
            if (destroyed) return;
            if (pending != null) {
                send(id, null, "MyKey is busy. Try again.", "InvalidStateError");
                return;
            }
            try {
                pending = new Pending(id, operation, uuid.isEmpty() ? null : UUID.fromString(uuid));
                switch (operation) {
                    case "choose" -> choose();
                    case "connect" -> connect();
                    case "read", "write" -> transfer(operation, encoded);
                    default -> fail("Unknown Bluetooth operation.", "NotSupportedError");
                }
            } catch (SecurityException error) {
                fail("Allow the Bluetooth permissions in Android settings and try again.", "SecurityError");
            } catch (IllegalArgumentException | IllegalStateException error) {
                fail("Bluetooth could not complete the operation. Check the connection and try again.", "OperationError");
            }
        });
    }

    @JavascriptInterface
    public void disconnect() {
        main.post(() -> {
            if (destroyed) return;
            stopScan();
            closeGatt();
            if (pending != null) fail("MyKey disconnected.", "NetworkError");
        });
    }

    void destroy() {
        destroyed = true;
        main.removeCallbacksAndMessages(null);
        stopScan();
        if (picker != null) picker.dismiss();
        closeGatt();
    }

    private String[] permissions() {
        return Build.VERSION.SDK_INT >= 31
                ? new String[]{Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT}
                : new String[]{Manifest.permission.ACCESS_FINE_LOCATION};
    }

    private boolean hasPermissions() {
        for (String permission : permissions()) {
            if (activity.checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) return false;
        }
        return true;
    }

    private void choose() {
        if (adapter == null) {
            fail("This Android device does not support Bluetooth LE.", "NotSupportedError");
        } else if (!hasPermissions()) {
            waitingForPermissions = true;
            activity.requestPermissions(permissions(), PERMISSION_REQUEST);
        } else {
            scan();
        }
    }

    void onPermissionResult(int code) {
        if (destroyed || code != PERMISSION_REQUEST || !waitingForPermissions || !isPending("choose")) return;
        waitingForPermissions = false;
        if (!hasPermissions()) {
            fail("Allow Bluetooth access to find MyKey.", "NotAllowedError");
            return;
        }
        scan();
    }

    private void scan() {
        if (!adapter.isEnabled() || adapter.getBluetoothLeScanner() == null) {
            fail("Turn on Bluetooth and try again.", "NetworkError");
            return;
        }
        found.clear();
        scanner = adapter.getBluetoothLeScanner();
        ScanFilter filter = new ScanFilter.Builder().setServiceUuid(new ParcelUuid(SETTINGS)).build();
        ScanSettings settings = new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build();
        scanner.startScan(Collections.singletonList(filter), settings, scanCallback);
        main.postDelayed(this::showPicker, SCAN_MS);
    }

    private final ScanCallback scanCallback = new ScanCallback() {
        @Override
        public void onScanResult(int callbackType, ScanResult result) {
            main.post(() -> {
                if (scanner == null || !isPending("choose")) return;
                BluetoothDevice device = result.getDevice();
                if (device.getBondState() == BluetoothDevice.BOND_BONDED) found.put(device.getAddress(), device);
            });
        }

        @Override
        public void onScanFailed(int errorCode) {
            main.post(() -> {
                if (scanner == null || !isPending("choose")) return;
                stopScan();
                fail("Bluetooth discovery failed (" + errorCode + "). Try again.", "NetworkError");
            });
        }
    };

    private void stopScan() {
        if (scanner == null) return;
        try {
            scanner.stopScan(scanCallback);
        } catch (SecurityException ignored) {
            // Android may revoke scan permission while the app is open.
        }
        scanner = null;
    }

    private void showPicker() {
        if (!isPending("choose")) return;
        stopScan();
        if (found.isEmpty()) {
            fail("No paired MyKey was discovered. " + PAIR_HINT, "NetworkError");
            return;
        }
        var devices = new ArrayList<>(found.values());
        var names = new String[devices.size()];
        for (int i = 0; i < devices.size(); i++) {
            BluetoothDevice device = devices.get(i);
            String name = device.getName();
            names[i] = (name == null ? "MyKey" : name) + "  ·  " + device.getAddress();
        }
        picker = new AlertDialog.Builder(activity)
                .setTitle("Connect MyKey")
                .setItems(names, (dialog, index) -> {
                    picker = null;
                    selected = devices.get(index);
                    complete("");
                })
                .setNegativeButton("Cancel", (dialog, which) -> cancelPicker())
                .setOnCancelListener(dialog -> cancelPicker())
                .show();
    }

    private void cancelPicker() {
        picker = null;
        fail("No device selected.", "NotFoundError");
    }

    private void connect() {
        if (selected == null || selected.getBondState() != BluetoothDevice.BOND_BONDED) {
            fail(PAIR_HINT, "NetworkError");
            return;
        }
        closeGatt();
        gatt = selected.connectGatt(activity, false, gattCallback, BluetoothDevice.TRANSPORT_LE);
        if (gatt == null) fail("Could not connect to MyKey.", "NetworkError");
        else startTimeout(CONNECTION_TIMEOUT_MS);
    }

    private final BluetoothGattCallback gattCallback = new BluetoothGattCallback() {
        @Override
        public void onConnectionStateChange(BluetoothGatt client, int status, int state) {
            main.post(() -> {
                if (client != gatt) return;
                if (status != BluetoothGatt.GATT_SUCCESS || state == BluetoothProfile.STATE_DISCONNECTED) {
                    boolean connected = service != null;
                    closeGatt();
                    if (pending != null) fail("MyKey disconnected. Wake it and reconnect.", "NetworkError");
                    if (connected) webView.evaluateJavascript("window.myKeyAndroidDisconnected()", null);
                } else if (state == BluetoothProfile.STATE_CONNECTED && isPending("connect")) {
                    if (!client.requestMtu(SETTINGS_MTU)) discover(client);
                    else main.postDelayed(() -> {
                        if (client == gatt && isPending("connect")) discover(client);
                    }, 2500);
                }
            });
        }

        @Override
        public void onMtuChanged(BluetoothGatt client, int value, int status) {
            main.post(() -> {
                if (client != gatt) return;
                if (status == BluetoothGatt.GATT_SUCCESS) mtu = value;
                if (isPending("connect")) discover(client);
            });
        }

        @Override
        public void onServicesDiscovered(BluetoothGatt client, int status) {
            main.post(() -> {
                if (client != gatt || !isPending("connect")) return;
                service = status == BluetoothGatt.GATT_SUCCESS ? client.getService(SETTINGS) : null;
                if (service == null) {
                    closeGatt();
                    fail("MyKey settings service is unavailable. " + PAIR_HINT, "NetworkError");
                    return;
                }
                JSONArray uuids = new JSONArray();
                for (BluetoothGattCharacteristic characteristic : service.getCharacteristics()) {
                    uuids.put(characteristic.getUuid().toString());
                }
                complete(uuids.toString());
            });
        }

        @Override
        public void onCharacteristicRead(BluetoothGatt client, BluetoothGattCharacteristic characteristic,
                                         byte[] value, int status) {
            handleRead(client, characteristic, value, status);
        }

        @Override
        @SuppressWarnings("deprecation")
        public void onCharacteristicRead(BluetoothGatt client, BluetoothGattCharacteristic characteristic, int status) {
            handleRead(client, characteristic, characteristic.getValue(), status);
        }

        @Override
        public void onCharacteristicWrite(BluetoothGatt client, BluetoothGattCharacteristic characteristic, int status) {
            main.post(() -> finishTransfer(client, characteristic, "write", status, ""));
        }
    };

    private void discover(BluetoothGatt client) {
        if (discoveryStarted) return;
        discoveryStarted = true;
        if (!client.discoverServices()) {
            closeGatt();
            fail("Could not discover MyKey settings.", "NetworkError");
        }
    }

    private void handleRead(BluetoothGatt client, BluetoothGattCharacteristic characteristic, byte[] value, int status) {
        String encoded = value == null ? "" : Base64.encodeToString(value, Base64.NO_WRAP);
        main.post(() -> finishTransfer(client, characteristic, "read", status, encoded));
    }

    private void finishTransfer(BluetoothGatt client, BluetoothGattCharacteristic characteristic,
                                String operation, int status, String value) {
        if (client != gatt || !isPending(operation) || !characteristic.getUuid().equals(pending.uuid())) return;
        if (status == BluetoothGatt.GATT_SUCCESS) complete(value);
        else if (status == BluetoothGatt.GATT_INSUFFICIENT_AUTHENTICATION ||
                status == BluetoothGatt.GATT_INSUFFICIENT_ENCRYPTION) {
            fail("MyKey requires an encrypted Bluetooth connection. " + PAIR_HINT, "SecurityError");
        } else {
            fail("MyKey " + operation + " failed (Bluetooth status " + status + ").", "OperationError");
        }
    }

    private void transfer(String operation, String encoded) {
        if (gatt == null || service == null) {
            fail("MyKey is disconnected.", "NetworkError");
            return;
        }
        BluetoothGattCharacteristic characteristic = service.getCharacteristic(pending.uuid());
        if (characteristic == null) {
            fail("This MyKey firmware does not expose that setting.", "NotFoundError");
            return;
        }
        boolean started;
        if ("read".equals(operation)) {
            started = gatt.readCharacteristic(characteristic);
        } else {
            byte[] bytes = Base64.decode(encoded, Base64.DEFAULT);
            if (bytes.length > mtu - 3) {
                fail("Bluetooth could not negotiate the transfer size for these settings. Reconnect and try again.", "NetworkError");
                return;
            }
            started = write(characteristic, bytes);
        }
        if (started) startTimeout(IO_TIMEOUT_MS);
        else fail("Android could not start the MyKey " + operation + ".", "OperationError");
    }

    @SuppressWarnings("deprecation")
    private boolean write(BluetoothGattCharacteristic characteristic, byte[] value) {
        int writeType = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT;
        if (Build.VERSION.SDK_INT >= 33) {
            return gatt.writeCharacteristic(characteristic, value, writeType) == BluetoothStatusCodes.SUCCESS;
        }
        characteristic.setWriteType(writeType);
        characteristic.setValue(value);
        return gatt.writeCharacteristic(characteristic);
    }

    private void startTimeout(int milliseconds) {
        timeout = () -> {
            boolean connected = service != null;
            closeGatt();
            fail("Bluetooth operation timed out. Reconnect to MyKey.", "TimeoutError");
            if (connected) webView.evaluateJavascript("window.myKeyAndroidDisconnected()", null);
        };
        main.postDelayed(timeout, milliseconds);
    }

    private void closeGatt() {
        BluetoothGatt previous = gatt;
        gatt = null;
        service = null;
        discoveryStarted = false;
        mtu = 23;
        if (previous != null) {
            try {
                previous.close();
            } catch (SecurityException ignored) {
                // The connection is already unusable if permission was revoked.
            }
        }
    }

    private boolean isPending(String operation) {
        return pending != null && operation.equals(pending.operation());
    }

    private void complete(String value) {
        finish(value, null, null);
    }

    private void fail(String error, String name) {
        finish(null, error, name);
    }

    private void finish(String result, String error, String name) {
        if (pending == null) return;
        int id = pending.id();
        pending = null;
        if (timeout != null) {
            main.removeCallbacks(timeout);
            timeout = null;
        }
        send(id, result, error, name);
    }

    private void send(int id, String value, String error, String name) {
        if (destroyed) return;
        webView.evaluateJavascript("window.myKeyAndroidResult(" + id + "," + quote(value) + "," +
                quote(error) + "," + quote(name) + ")", null);
    }

    private static String quote(String value) {
        return value == null ? "null" : JSONObject.quote(value);
    }
}
