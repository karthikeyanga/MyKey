(() => {
  "use strict";
  const pending = new Map();
  let nextId = 0, selected;

  function request(operation, uuid = "", value = "") {
    return new Promise((resolve, reject) => {
      const id = ++nextId;
      pending.set(id, {resolve, reject});
      MyKeyAndroid.request(id, operation, uuid, value);
    });
  }

  window.myKeyAndroidResult = (id, value, error, name) => {
    const operation = pending.get(id);
    if (!operation) return;
    pending.delete(id);
    if (error) operation.reject(new DOMException(error, name || "OperationError"));
    else operation.resolve(value);
  };

  window.myKeyAndroidDisconnected = () => {
    if (!selected?.gatt.connected) return;
    selected.gatt.connected = false;
    selected.dispatchEvent(new Event("gattserverdisconnected"));
  };

  function getCharacteristic(uuid) {
    return {
      async readValue() {
        const encoded = await request("read", uuid);
        return new DataView(Uint8Array.from(atob(encoded), letter => letter.charCodeAt(0)).buffer);
      },
      async writeValueWithResponse(value) {
        const bytes = ArrayBuffer.isView(value)
          ? new Uint8Array(value.buffer, value.byteOffset, value.byteLength)
          : new Uint8Array(value);
        await request("write", uuid, btoa(String.fromCharCode(...bytes)));
      }
    };
  }

  window.myKeyBluetooth = {
    async requestDevice() {
      await request("choose");
      const device = new EventTarget();
      device.gatt = {
        connected: false,
        async connect() {
          const characteristics = new Set(JSON.parse(await request("connect")));
          this.connected = true;
          return {
            async getPrimaryService() {
              return {
                async getCharacteristic(uuid) {
                  if (!characteristics.has(uuid)) throw new DOMException("Characteristic unavailable.", "NotFoundError");
                  return getCharacteristic(uuid);
                }
              };
            }
          };
        },
        disconnect() {
          MyKeyAndroid.disconnect();
          if (this.connected) {
            this.connected = false;
            device.dispatchEvent(new Event("gattserverdisconnected"));
          }
        }
      };
      selected = device;
      return device;
    }
  };
})();
