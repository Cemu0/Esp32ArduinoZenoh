#include <Arduino.h>
#include <WiFi.h>
#include <zenoh-pico.h>
#include "secret.h"

#if Z_FEATURE_SUBSCRIPTION == 1

#define MODE    "client"
#define LOCATOR ""

// ROS 2 → Zenoh key expression format used by rmw_zenoh_cpp:
// <domain_id>/<topic>/<dds_type>/<type_hash>
// Use /** to match any type hash suffix.
#define ROS2_DOMAIN  "0"
#define ROS2_TOPIC   "chatter"
#define ROS2_TYPE    "std_msgs::msg::dds_::String_"
#define KEYEXPR      ROS2_DOMAIN "/" ROS2_TOPIC "/" ROS2_TYPE "/**"
// #define KEYEXPR "0/chatter/**"

z_owned_session_t s;
z_owned_subscriber_t sub;

// Convert DDS mangled type "std_msgs::msg::dds_::String_" → "std_msgs/msg/String"
// Writes result into buf, returns buf.
static const char *dds_type_to_ros2(const char *dds, char *buf, size_t buflen) {
    // Copy and work in-place
    strncpy(buf, dds, buflen - 1);
    buf[buflen - 1] = '\0';

    // Replace "::" with "/"
    char *out = buf;
    char tmp[128];
    tmp[0] = '\0';
    char *p = buf;
    size_t ti = 0;
    while (*p) {
        if (p[0] == ':' && p[1] == ':') {
            tmp[ti++] = '/';
            p += 2;
        } else {
            tmp[ti++] = *p++;
        }
        if (ti >= sizeof(tmp) - 1) break;
    }
    tmp[ti] = '\0';

    // Remove "/dds_/" segment
    char *dds_seg = strstr(tmp, "/dds_/");
    if (dds_seg) memmove(dds_seg, dds_seg + 5, strlen(dds_seg + 5) + 1);

    // Remove trailing underscore before end of string
    size_t len = strlen(tmp);
    if (len > 0 && tmp[len - 1] == '_') tmp[len - 1] = '\0';

    strncpy(buf, tmp, buflen - 1);
    return buf;
}

// Extract the Nth '/'-delimited segment from a key expression string.
// Returns pointer into key (not null-terminated) and sets *out_len.
static const char *key_segment(const char *key, size_t key_len, int n, size_t *out_len) {
    int seg = 0;
    const char *start = key;
    for (size_t i = 0; i <= key_len; i++) {
        if (i == key_len || key[i] == '/') {
            if (seg == n) {
                *out_len = &key[i] - start;
                return start;
            }
            seg++;
            start = &key[i + 1];
        }
    }
    *out_len = 0;
    return NULL;
}

// ROS 2 std_msgs/String CDR layout:
// [0-3]  header
// [4-7]  string length (uint32 LE, includes null terminator)
// [8..N] string + null terminator
static void print_ros2_string(const uint8_t *buf, size_t len) {
    if (len < 9) return;
    uint32_t str_len;
    memcpy(&str_len, buf + 4, 4);
    if (str_len == 0 || 8 + str_len > len) return;
    Serial.write((const char *)(buf + 8), str_len - 1);
}

static void on_sample(z_loaned_sample_t *sample, void *) {
    // --- Key expression: extract topic and type ---
    z_view_string_t key_str;
    z_keyexpr_as_view_string(z_sample_keyexpr(sample), &key_str);
    const char *key = z_string_data(z_view_string_loan(&key_str));
    size_t key_len  = z_string_len(z_view_string_loan(&key_str));

    // segment 1 = topic name, segment 2 = DDS type
    size_t topic_len = 0, type_len = 0;
    const char *topic_seg = key_segment(key, key_len, 1, &topic_len);
    const char *type_seg  = key_segment(key, key_len, 2, &type_len);

    char topic[64] = "<unknown>";
    char dds_type[128] = "";
    char ros2_type[128] = "";

    if (topic_seg && topic_len < sizeof(topic))  { memcpy(topic, topic_seg, topic_len); topic[topic_len] = '\0'; }
    if (type_seg  && type_len  < sizeof(dds_type)) { memcpy(dds_type, type_seg, type_len); dds_type[type_len] = '\0'; }
    dds_type_to_ros2(dds_type, ros2_type, sizeof(ros2_type));

    // --- Payload ---
    z_owned_bytes_t payload;
    z_bytes_clone(&payload, z_sample_payload(sample));
    z_owned_slice_t slice;
    z_bytes_to_slice(z_bytes_loan(&payload), &slice);
    const uint8_t *data = z_slice_data(z_slice_loan(&slice));
    size_t data_len     = z_slice_len(z_slice_loan(&slice));

    Serial.print(">> topic: /");
    Serial.print(topic);
    Serial.print("  type: ");
    Serial.print(ros2_type);
    Serial.print("  msg: ");
    print_ros2_string(data, data_len);
    Serial.println();

    z_slice_drop(z_slice_move(&slice));
    z_bytes_drop(z_bytes_move(&payload));
}

void setup() {
    Serial.begin(115200);
    while (!Serial) { delay(1000); }

    Serial.print("Connecting to WiFi...");
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    while (WiFi.status() != WL_CONNECTED) { delay(1000); }
    Serial.print("OK — IP: ");
    Serial.println(WiFi.localIP());

    delay(1000);

    z_owned_config_t config;
    z_config_default(&config);
    zp_config_insert(z_config_loan_mut(&config), Z_CONFIG_MODE_KEY, MODE);
    if (strlen(LOCATOR) > 0)
        zp_config_insert(z_config_loan_mut(&config), Z_CONFIG_CONNECT_KEY, LOCATOR);

    Serial.print("Opening Zenoh Session...");
    if (z_open(&s, z_config_move(&config), NULL) < 0) {
        Serial.println("FAILED");
        while (1) { ; }
    }
    Serial.println("OK");

    zp_start_read_task(z_session_loan_mut(&s), NULL);
    zp_start_lease_task(z_session_loan_mut(&s), NULL);

    z_owned_closure_sample_t closure;
    z_closure_sample(&closure, on_sample, NULL, NULL);
    z_view_keyexpr_t ke;
    z_view_keyexpr_from_str_unchecked(&ke, KEYEXPR);
    if (z_declare_subscriber(z_session_loan(&s), &sub, z_view_keyexpr_loan(&ke),
                             z_closure_sample_move(&closure), NULL) < 0) {
        Serial.println("Unable to declare subscriber.");
        return;
    }
    Serial.print("Subscribed to: ");
    Serial.println(KEYEXPR);
}

void loop() {
    delay(1000);
}

#else
void setup() {
    Serial.println("ERROR: Z_FEATURE_SUBSCRIPTION not enabled.");
}
void loop() {}
#endif
