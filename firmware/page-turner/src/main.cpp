// The page turner: turns Songbook Pro's pages and changes its songs from the rig's own switches,
// and brings Songbook Pro's program changes in. Guide: docs/page-turner.md.
//
// A Seeed XIAO ESP32-S3 on a USB lead. To the computer it is a USB MIDI device called
// "GigRig Pages". To the tablet it is, by its mode (the app sets it, the board remembers it):
//   1  a Bluetooth MIDI device (as Tom's WIDI Jack is): Songbook Pro learns the rig's page
//      messages as a "MIDI pedal", and its own program changes come back the same way
//   2  a Bluetooth keyboard (as his M-Vave Chocolate is): the four arrow keys
//   3  both at once
// Each mode shows the tablet its own name and its own Bluetooth address, so the tablet never
// mixes up what it learned about one with another.
//
// Everything about messages, keys and their timing is in firmware/shared/PageMessages.h, which
// the app is built from too and whose logic the app's self-test checks. This file is only the
// wiring to USB and Bluetooth, and it has NOT RUN ON HARDWARE until Tom says so.

#include <Arduino.h>
#include <Preferences.h>
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <USB.h>
#include <USBMIDI.h>
#include <atomic>

#include "PageMessages.h"

using namespace gigrig;

namespace
{
const char* const usbName = "GigRig Pages";

// Bluetooth MIDI's own numbers (the MIDI makers' standard).
const char* const midiServiceId = "03B80E5A-EDE8-4B33-A751-6CE34EC4C700";
const char* const midiPortId    = "7772E5DB-3868-4112-A1A9-F2669D106BF3";

// What a keyboard tells the tablet about itself: eight modifier keys, six ordinary keys held at
// once, and the lock lights (unused, but some tablets ask for them).
const uint8_t keyboardMap[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91, 0x02,
    0x95, 0x01, 0x75, 0x03, 0x91, 0x01,
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
    0xC0
};

USBMIDI usbMidi (usbName);
Preferences memory;

int mode = pagemsg::modeMidi;
NimBLEServer* server = nullptr;
NimBLEHIDDevice* keyboard = nullptr;
NimBLECharacteristic* keys = nullptr;
NimBLECharacteristic* midiPort = nullptr;

// Set by the Bluetooth side (its own thread), read by loop().
std::atomic<bool> linked { false }, midiOpen { false }, keysOpen { false }, changed { true };
QueueHandle_t fromTablet = nullptr;         // MIDI messages from the tablet, waiting to go to the computer

pagemsg::KeyQueue keyQueue;
uint32_t statusSentAt = 0;

//==============================================================================
void toComputer (const pagemsg::Message& m)
{
    if (m.length == 0)
        return;

    midiEventPacket_t packet { pagemsg::usbHeaderFor (m.status), m.status, m.data1, m.data2 };
    usbMidi.writePacket (&packet);
}

void sendStatus()
{
    const uint8_t status = (uint8_t) (0xB0 | (pagemsg::channel - 1));
    toComputer (pagemsg::makeMessage (status, pagemsg::ccStatus,
                                      (uint8_t) pagemsg::statusFor (mode, linked.load(), midiOpen.load(), keysOpen.load())));
    toComputer (pagemsg::makeMessage (status, pagemsg::ccProgram, pagemsg::program));
    statusSentAt = millis();
}

//==============================================================================
struct LinkWatch final : NimBLEServerCallbacks
{
    void onConnect (NimBLEServer*, NimBLEConnInfo&) override
    {
        linked = true;
        changed = true;
    }

    void onDisconnect (NimBLEServer*, NimBLEConnInfo&, int) override
    {
        linked = midiOpen = keysOpen = false;
        changed = true;
    }
};

struct MidiWatch final : NimBLECharacteristicCallbacks
{
    void onWrite (NimBLECharacteristic* c, NimBLEConnInfo&) override
    {
        const auto value = c->getValue();

        pagemsg::fromBluetooth (value.data(), (int) value.size(), [] (const pagemsg::Message& m)
        {
            if (fromTablet != nullptr)
                xQueueSend (fromTablet, &m, 0);     // full: the message is dropped, never waited for
        });
    }

    void onSubscribe (NimBLECharacteristic*, NimBLEConnInfo&, uint16_t subscribed) override
    {
        midiOpen = subscribed != 0;
        changed = true;
    }
};

struct KeysWatch final : NimBLECharacteristicCallbacks
{
    void onSubscribe (NimBLECharacteristic*, NimBLEConnInfo&, uint16_t subscribed) override
    {
        keysOpen = subscribed != 0;
        changed = true;
    }
};

LinkWatch linkWatch;
MidiWatch midiWatch;
KeysWatch keysWatch;

//==============================================================================
const char* bluetoothName()
{
    return mode == pagemsg::modeKeyboard ? "GigRig Keys"
         : mode == pagemsg::modeBoth     ? "GigRig Pages+Keys"
                                         : "GigRig Pages";
}

void startBluetooth()
{
    NimBLEDevice::init (bluetoothName());

    // An address of its own for each mode, made from the chip's serial number, so the tablet
    // keeps what it learned about each mode apart. If the chip refuses, its own address is used.
    {
        const uint64_t serial = ESP.getEfuseMac();
        uint8_t address[6];

        for (int i = 0; i < 6; ++i)
            address[i] = (uint8_t) (serial >> (8 * i));

        address[0] = (uint8_t) (address[0] + mode);
        address[5] |= 0xC0;         // the mark of a made-up address that never changes

        if (NimBLEDevice::setOwnAddr (address))
            NimBLEDevice::setOwnAddrType (BLE_OWN_ADDR_RANDOM);
    }

    if (pagemsg::modeHasKeyboard (mode))
    {
        // A keyboard has to be paired; the tablet does it with no code to type.
        NimBLEDevice::setSecurityAuth (true, false, true);
        NimBLEDevice::setSecurityIOCap (BLE_HS_IO_NO_INPUT_OUTPUT);
    }

    server = NimBLEDevice::createServer();
    server->setCallbacks (&linkWatch, false);
    server->advertiseOnDisconnect (true);

    auto* advertising = NimBLEDevice::getAdvertising();

    if (pagemsg::modeHasKeyboard (mode))
    {
        keyboard = new NimBLEHIDDevice (server);
        keys = keyboard->getInputReport (1);
        keys->setCallbacks (&keysWatch);
        keyboard->getOutputReport (1);
        keyboard->setManufacturer ("GigRig");
        keyboard->setPnp (0x02, 0x303A, 0x8201, 0x0100);
        keyboard->setHidInfo (0x00, 0x01);
        keyboard->setReportMap ((uint8_t*) keyboardMap, sizeof (keyboardMap));
        keyboard->setBatteryLevel (100);

        advertising->setAppearance (0x03C1);        // "a keyboard"
        advertising->addServiceUUID (keyboard->getHidService()->getUUID());
    }

    if (pagemsg::modeHasMidi (mode))
    {
        auto* service = server->createService (midiServiceId);
        midiPort = service->createCharacteristic (midiPortId, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE
                                                                | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::NOTIFY);
        midiPort->setCallbacks (&midiWatch);
        advertising->addServiceUUID (midiServiceId);
    }

    server->start();

    advertising->enableScanResponse (true);
    advertising->setName (bluetoothName());
    advertising->start();
}

void stopBluetooth()
{
    keyQueue.clear();
    NimBLEDevice::deinit (true);        // ends the link and frees the server and everything on it
    delete keyboard;
    keyboard = nullptr;
    server = nullptr;
    keys = midiPort = nullptr;
    linked = midiOpen = keysOpen = false;
}

void sendKey (uint8_t key)
{
    if (keys == nullptr || ! linked.load())
        return;

    uint8_t report[8] = { 0, 0, key, 0, 0, 0, 0, 0 };
    keys->setValue (report, sizeof (report));
    keys->notify();
}

//==============================================================================
/** A message from the computer: one of the board's own, or one to pass on to the tablet. */
void fromComputer (const pagemsg::Message& m)
{
    if (m.length == 0)
        return;

    if (! pagemsg::isOwnMessage (m.status, m.data1))
    {
        if (midiPort != nullptr && linked.load() && midiOpen.load())
        {
            uint8_t packet[5];
            const int length = pagemsg::toBluetooth (m, millis(), packet);
            midiPort->notify (packet, (size_t) length);
        }

        return;
    }

    switch (m.data1)
    {
        case pagemsg::ccMode:
            if (pagemsg::isMode (m.data2) && m.data2 != mode)
            {
                stopBluetooth();
                mode = m.data2;
                memory.putUChar ("mode", (uint8_t) mode);
                startBluetooth();
            }
            changed = true;
            break;

        case pagemsg::ccAsk:
            changed = true;
            break;

        case pagemsg::ccForget:
            if (m.data2 == 127)
            {
                stopBluetooth();
                NimBLEDevice::init (bluetoothName());
                NimBLEDevice::deleteAllBonds();
                NimBLEDevice::deinit (true);
                startBluetooth();
                changed = true;
            }
            break;

        case pagemsg::ccKey:
            if (keys != nullptr && linked.load())
                keyQueue.add (pagemsg::keyFor (m.data2));
            break;

        default:
            break;
    }
}

/** The board's light: steady while a tablet is connected, a short blink each second while waiting for one. */
void showLight()
{
   #ifdef LED_BUILTIN
    const bool on = linked.load() || (millis() % 1000) < 60;
    digitalWrite (LED_BUILTIN, on ? LOW : HIGH);        // this board's light is on when its pin is low
   #endif
}
} // namespace

//==============================================================================
void setup()
{
   #ifdef LED_BUILTIN
    pinMode (LED_BUILTIN, OUTPUT);
   #endif

    fromTablet = xQueueCreate (64, sizeof (pagemsg::Message));

    memory.begin ("pages", false);
    const int remembered = memory.getUChar ("mode", pagemsg::modeMidi);
    mode = pagemsg::isMode (remembered) ? remembered : pagemsg::modeMidi;

    USB.productName (usbName);
    USB.manufacturerName ("GigRig");
    usbMidi.begin();
    USB.begin();

    startBluetooth();
}

void loop()
{
    // From the computer.
    midiEventPacket_t packet;

    while (usbMidi.readPacket (&packet))
        fromComputer (pagemsg::fromUsb (packet.header, packet.byte1, packet.byte2, packet.byte3));

    // From the tablet (Songbook Pro's program changes) on to the computer.
    pagemsg::Message m;

    while (xQueueReceive (fromTablet, &m, 0) == pdTRUE)
        toComputer (m);

    // Keys waiting to be pressed and let go.
    uint8_t key = 0;

    switch (keyQueue.step (millis(), key))
    {
        case pagemsg::KeyQueue::press:      sendKey (key); break;
        case pagemsg::KeyQueue::release:    sendKey (0); break;
        default:                            break;
    }

    if (changed.exchange (false) || millis() - statusSentAt >= (uint32_t) pagemsg::statusEveryMillis)
        sendStatus();

    showLight();
    delay (1);
}
