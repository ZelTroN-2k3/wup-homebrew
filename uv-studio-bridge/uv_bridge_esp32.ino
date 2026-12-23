/* uv_bridge_esp32.ino — Pont Wi-Fi autonome ESP32 <-> Quansheng UV-K1 (Prise Kenwood K1)
 * pour l'application UV Studio (.wup) sur Wii U GamePad.
 *
 * Materiel :
 *   - N'importe quel ESP32 / ESP32-C3 / ESP32-S3 (logique native 3.3V, compatible direct UV-K1 !)
 *   - Cable Kenwood K1 (double jack 2.5mm + 3.5mm) :
 *       ESP32 TX (GPIO17) -> Jack 2.5mm Bague (Ring)   = RX Quansheng
 *       ESP32 RX (GPIO16) <- Jack 3.5mm Corps (Sleeve) = TX Quansheng
 *       ESP32 GND         -- Jack 2.5mm Corps (Sleeve) = GND Quansheng
 *
 * Fonctionnement :
 *   - Se connecte a votre Wi-Fi domestique
 *   - Repond au bouton [Auto-Detecter] du GamePad sur UDP 38401
 *   - Relaie en temps reel TCP port 38400 <-> Serial2 (38400 8N1)
 */
#include <WiFi.h>
#include <WiFiUdp.h>

// ---- A configurer ----
const char* WIFI_SSID = "VOTRE_SSID_WIFI";
const char* WIFI_PASS = "VOTRE_MOT_DE_PASSE";

#define RADIO_RX_PIN    16      // GPIO RX ESP32 <- TX Quansheng (3.5mm Sleeve)
#define RADIO_TX_PIN    17      // GPIO TX ESP32 -> RX Quansheng (2.5mm Ring)
#define RADIO_BAUD      38400
#define TCP_PORT        38400
#define DISCOVERY_PORT  38401

WiFiServer server(TCP_PORT);
WiFiClient client;
WiFiUDP udp;

void setup() {
    Serial.begin(115200);
    Serial2.begin(RADIO_BAUD, SERIAL_8N1, RADIO_RX_PIN, RADIO_TX_PIN);

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.print("Connexion Wi-Fi");
    while (WiFi.status() != WL_CONNECTED) {
        delay(400);
        Serial.print(".");
    }
    Serial.printf("\nConnecte ! IP ESP32 = %s\n", WiFi.localIP().toString().c_str());

    server.begin();
    server.setNoDelay(true);
    udp.begin(DISCOVERY_PORT);
    Serial.printf("Pont UV Studio pret (TCP %d / UDP %d / UART %d)\n",
                  TCP_PORT, DISCOVERY_PORT, RADIO_BAUD);
}

void loop() {
    // 1. Repondre a l'auto-decouverte LAN du GamePad
    int pktSize = udp.parsePacket();
    if (pktSize > 0) {
        char buf[64];
        int n = udp.read(buf, sizeof(buf) - 1);
        if (n > 0) {
            buf[n] = 0;
            if (strncmp(buf, "UVSTUDIO_DISCOVER", 17) == 0) {
                char rep[64];
                snprintf(rep, sizeof(rep), "UVBRIDGE:%d:ESP32 UV-K1", TCP_PORT);
                udp.beginPacket(udp.remoteIP(), udp.remotePort());
                udp.print(rep);
                udp.endPacket();
            }
        }
    }

    // 2. Accepter un client GamePad
    if (server.hasClient()) {
        if (client && client.connected()) client.stop();
        client = server.available();
        client.setNoDelay(true);
        Serial.println("GamePad connecte !");
    }

    // 3. Relais bidirectionnel transparent TCP <-> UART Quansheng
    if (client && client.connected()) {
        uint8_t buf[512];
        int avail = client.available();
        if (avail > 0) {
            int n = client.read(buf, avail > (int)sizeof(buf) ? sizeof(buf) : avail);
            if (n > 0) Serial2.write(buf, n);
        }
        int savail = Serial2.available();
        if (savail > 0) {
            int n = Serial2.readBytes(buf, savail > (int)sizeof(buf) ? sizeof(buf) : savail);
            if (n > 0) client.write(buf, n);
        }
    } else {
        // Vider le buffer serie si aucun client n'est connecte
        while (Serial2.available()) Serial2.read();
    }
}
