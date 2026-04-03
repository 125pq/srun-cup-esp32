// CUP campus srun login sketch for Arduino ESP32.
// Fill credentials and board settings in Config.h.

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <mbedtls/md.h>
#include <mbedtls/md5.h>
#include <mbedtls/sha1.h>
#include <vector>

#include "Config.h"

static WiFiClientSecure gTls;

static const char *kOperatorSuffixCandidates[] = {"", "xn", "cmcc", "cucc", "ctcc"};
static String gDetectedAcId;
static String gPortalCookie;
static bool gWifiStatusMonitorEnabled = WIFI_STATUS_MONITOR_DEFAULT;
static uint32_t gLastWifiStatusPrintMs = 0;

static const char *wifiStatusText(wl_status_t st) {
	switch (st) {
		case WL_IDLE_STATUS: return "IDLE";
		case WL_NO_SSID_AVAIL: return "NO_SSID_AVAIL";
		case WL_SCAN_COMPLETED: return "SCAN_COMPLETED";
		case WL_CONNECTED: return "CONNECTED";
		case WL_CONNECT_FAILED: return "CONNECT_FAILED";
		case WL_CONNECTION_LOST: return "CONNECTION_LOST";
		case WL_DISCONNECTED: return "DISCONNECTED";
		default: return "UNKNOWN";
	}
}

static void printWiFiStatusOnce() {
	wl_status_t st = WiFi.status();
	if (st == WL_CONNECTED) {
		Serial.print("[wifi] connected, ip=");
		Serial.print(WiFi.localIP());
		Serial.print(", rssi=");
		Serial.println(WiFi.RSSI());
		return;
	}

	Serial.print("[wifi] not connected, status=");
	Serial.println(static_cast<int>(st));
	Serial.print("[wifi] status text: ");
	Serial.println(wifiStatusText(st));
}

static void scanCampusSSIDs() {
	Serial.println("[wifi] scanning campus SSIDs...");
	int n = WiFi.scanNetworks(false, true);
	if (n <= 0) {
		Serial.println("[wifi] no SSID found");
		return;
	}

	for (int i = 0; i < n; i++) {
		String ssid = WiFi.SSID(i);
		for (size_t j = 0; j < WIFI_SSID_CANDIDATE_COUNT; j++) {
			if (ssid == WIFI_SSID_CANDIDATES[j]) {
				bool openNet = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);
				Serial.printf("  [%02d] %s (RSSI=%d, %s)\n", i, ssid.c_str(), WiFi.RSSI(i), openNet ? "open" : "secured");
			}
		}
	}
}

static bool connectOpenSSID(const char *ssid, uint32_t timeoutMs) {
	WiFi.disconnect(true, true);
	delay(200);
	Serial.print("[wifi] connecting to: ");
	Serial.println(ssid);
	WiFi.begin(ssid);

	uint32_t start = millis();
	while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
		delay(300);
		Serial.print('.');
	}
	Serial.println();

	if (WiFi.status() == WL_CONNECTED) {
		Serial.print("[wifi] connected to ");
		Serial.print(ssid);
		Serial.print(", ip=");
		Serial.println(WiFi.localIP());
		return true;
	}

	Serial.print("[wifi] failed: ");
	Serial.print(ssid);
	Serial.print(", status=");
	Serial.print(static_cast<int>(WiFi.status()));
	Serial.print(" (");
	Serial.print(wifiStatusText(WiFi.status()));
	Serial.println(")");
	return false;
}

static bool connectWiFi(uint32_t timeoutMs = 20000) {
	WiFi.mode(WIFI_STA);
	for (size_t i = 0; i < WIFI_SSID_CANDIDATE_COUNT; i++) {
		if (connectOpenSSID(WIFI_SSID_CANDIDATES[i], timeoutMs)) {
			return true;
		}
	}
	Serial.println("[wifi] campus SSID connect failed");
	scanCampusSSIDs();
	return false;
}

static void handleSerialCommand() {
	if (!Serial.available()) {
		return;
	}

	String cmd = Serial.readStringUntil('\n');
	cmd.trim();
	cmd.toLowerCase();

	if (cmd == "wifi on") {
		gWifiStatusMonitorEnabled = true;
		Serial.println("[wifi-monitor] enabled");
		printWiFiStatusOnce();
		return;
	}

	if (cmd == "wifi off") {
		gWifiStatusMonitorEnabled = false;
		Serial.println("[wifi-monitor] disabled");
		return;
	}

	if (cmd == "wifi status") {
		printWiFiStatusOnce();
		return;
	}

	if (cmd == "wifi scan") {
		scanCampusSSIDs();
		return;
	}

	if (cmd == "wifi reconnect") {
		Serial.println("[wifi] reconnect requested...");
		connectWiFi(20000);
		printWiFiStatusOnce();
		return;
	}

	if (cmd.length() > 0) {
		Serial.println("[wifi-monitor] commands: wifi on | wifi off | wifi status | wifi scan | wifi reconnect");
	}
}

static String urlEncode(const String &input) {
	String out;
	out.reserve(input.length() * 3);
	const char *hex = "0123456789ABCDEF";
	for (size_t i = 0; i < input.length(); i++) {
		uint8_t c = static_cast<uint8_t>(input[i]);
		bool safe = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
						(c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
		if (safe) {
			out += static_cast<char>(c);
		} else {
			out += '%';
			out += hex[(c >> 4) & 0x0F];
			out += hex[c & 0x0F];
		}
	}
	return out;
}

static bool httpGETPlain(const String &url, String &body, int timeoutMs = 10000);
static bool httpGETWithReferer(const String &url, const String &referer, String &body, int timeoutMs = 10000);

static bool parseJSONP(const String &jsonp, String &jsonOut) {
	int l = jsonp.indexOf('(');
	int r = jsonp.lastIndexOf(')');
	if (l < 0 || r <= l) {
		return false;
	}
	jsonOut = jsonp.substring(l + 1, r);
	return true;
}

static bool extractJsonStringField(const String &json, const String &key, String &valueOut) {
	String pattern = "\"" + key + "\":\"";
	int pos = json.indexOf(pattern);
	if (pos < 0) {
		return false;
	}
	int start = pos + pattern.length();
	int end = json.indexOf('"', start);
	if (end < 0) {
		return false;
	}
	valueOut = json.substring(start, end);
	return true;
}

static bool extractJsonNumberField(const String &json, const String &key, String &valueOut) {
	String pattern = "\"" + key + "\":";
	int pos = json.indexOf(pattern);
	if (pos < 0) {
		return false;
	}
	int start = pos + pattern.length();
	while (start < json.length() && (json[start] == ' ' || json[start] == '"')) {
		start++;
	}
	int end = start;
	while (end < json.length() && json[end] >= '0' && json[end] <= '9') {
		end++;
	}
	if (end <= start) {
		return false;
	}
	valueOut = json.substring(start, end);
	return true;
}

static bool httpGET(const String &url, String &body, int timeoutMs = 10000) {
	return httpGETPlain(url, body, timeoutMs);
}

static bool httpGETWithReferer(const String &url, const String &referer, String &body, int timeoutMs) {
	HTTPClient http;
	http.setTimeout(timeoutMs);
	http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
	if (!http.begin(gTls, url)) {
		return false;
	}
	http.addHeader("User-Agent", "Mozilla/5.0");
	if (gPortalCookie.length() > 0) {
		http.addHeader("Cookie", gPortalCookie);
	}
	if (referer.length() > 0) {
		http.addHeader("Referer", referer);
	}
	int code = http.GET();
	body = http.getString();
	http.end();
	return code > 0;
}

static bool httpGETPlain(const String &url, String &body, int timeoutMs) {
	WiFiClient client;
	HTTPClient http;
	http.setTimeout(timeoutMs);
	http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
	if (!http.begin(client, url)) {
		return false;
	}
	http.addHeader("User-Agent", "Mozilla/5.0");
	if (gPortalCookie.length() > 0) {
		http.addHeader("Cookie", gPortalCookie);
	}
	int code = http.GET();
	body = http.getString();
	http.end();
	return code > 0;
}

static bool prefetchPortalPage(const String &acId) {
	String body;
	String referer = String(SRUN_BASE) + "/srun_portal_pc?ac_id=" + acId + "&theme=pro";
	String url = referer;
	Serial.print("[prefetch] ");
	Serial.println(url);
	HTTPClient http;
	http.setTimeout(8000);
	http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
	if (!http.begin(gTls, url)) {
		return false;
	}
	const char *headerKeys[] = {"Set-Cookie"};
	http.collectHeaders(headerKeys, 1);
	http.addHeader("User-Agent", "Mozilla/5.0");
	int code = http.GET();
	body = http.getString();
	String cookie = http.header("Set-Cookie");
	http.end();
	if (cookie.length() > 0) {
		int semi = cookie.indexOf(';');
		gPortalCookie = semi > 0 ? cookie.substring(0, semi) : cookie;
		gPortalCookie.trim();
		Serial.print("[prefetch] cookie=");
		Serial.println(gPortalCookie);
	}
	return code > 0;
}

static String md5Hex(const String &src) {
	uint8_t digest[16];
	mbedtls_md5(reinterpret_cast<const unsigned char *>(src.c_str()), src.length(), digest);
	static const char *hex = "0123456789abcdef";
	String out;
	out.reserve(32);
	for (int i = 0; i < 16; i++) {
		out += hex[(digest[i] >> 4) & 0x0F];
		out += hex[digest[i] & 0x0F];
	}
	return out;
}

static String hmacMd5Hex(const String &key, const String &message) {
	uint8_t digest[16];
	const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_MD5);
	if (info == nullptr) {
		return String();
	}

	mbedtls_md_context_t ctx;
	mbedtls_md_init(&ctx);
	if (mbedtls_md_setup(&ctx, info, 1) != 0) {
		mbedtls_md_free(&ctx);
		return String();
	}

	mbedtls_md_hmac_starts(&ctx, reinterpret_cast<const unsigned char *>(key.c_str()), key.length());
	mbedtls_md_hmac_update(&ctx, reinterpret_cast<const unsigned char *>(message.c_str()), message.length());
	mbedtls_md_hmac_finish(&ctx, digest);
	mbedtls_md_free(&ctx);

	static const char *hex = "0123456789abcdef";
	String out;
	out.reserve(32);
	for (int i = 0; i < 16; i++) {
		out += hex[(digest[i] >> 4) & 0x0F];
		out += hex[digest[i] & 0x0F];
	}
	return out;
}

static String sha1Hex(const String &src) {
	uint8_t hash[20];
	mbedtls_sha1(reinterpret_cast<const unsigned char *>(src.c_str()), src.length(), hash);
	static const char *hex = "0123456789abcdef";
	String out;
	out.reserve(40);
	for (int i = 0; i < 20; i++) {
		out += hex[(hash[i] >> 4) & 0x0F];
		out += hex[hash[i] & 0x0F];
	}
	return out;
}

static std::vector<uint32_t> sencodeBytes(const std::vector<uint8_t> &src, bool appendLen) {
	const int len = static_cast<int>(src.size());
	int n = (len + 3) / 4;
	std::vector<uint32_t> v(n, 0);
	for (int i = 0; i < len; i++) {
		v[i / 4] |= static_cast<uint32_t>(src[i]) << ((i % 4) * 8);
	}
	if (appendLen) {
		v.push_back(static_cast<uint32_t>(len));
	}
	return v;
}

static std::vector<uint8_t> lencodeBytes(const std::vector<uint32_t> &v, bool useLen) {
	std::vector<uint8_t> out;
	out.reserve(v.size() * 4);
	for (size_t i = 0; i < v.size(); i++) {
		uint32_t x = v[i];
		out.push_back(static_cast<uint8_t>(x & 0xFF));
		out.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
		out.push_back(static_cast<uint8_t>((x >> 16) & 0xFF));
		out.push_back(static_cast<uint8_t>((x >> 24) & 0xFF));
	}
	if (!useLen || v.empty()) {
		return out;
	}
	uint32_t m = v.back();
	if (m > static_cast<uint32_t>(out.size())) {
		return std::vector<uint8_t>();
	}
	out.resize(static_cast<size_t>(m));
	return out;
}

static const char *CUSTOM_B64_ALPHABET = "LVoJPiCN2R8G90yg+hmFHuacZ1OWMnrsSTXkYpUq/3dlbfKwv6xztjI7DeBE45QA";
static const uint32_t XXTEA_DELTA = 0x9E3779B9;

static String customBase64(const std::vector<uint8_t> &bytes) {
	String out;
	size_t i = 0;
	while (i < bytes.size()) {
		uint8_t b0 = bytes[i++];
		bool hasB1 = i < bytes.size();
		uint8_t b1 = hasB1 ? bytes[i++] : 0;
		bool hasB2 = i < bytes.size();
		uint8_t b2 = hasB2 ? bytes[i++] : 0;

		out += CUSTOM_B64_ALPHABET[(b0 >> 2) & 0x3F];
		out += CUSTOM_B64_ALPHABET[((b0 & 0x03) << 4) | ((b1 >> 4) & 0x0F)];
		if (!hasB1) {
			out += "==";
			continue;
		}
		out += CUSTOM_B64_ALPHABET[((b1 & 0x0F) << 2) | ((b2 >> 6) & 0x03)];
		if (!hasB2) {
			out += '=';
			continue;
		}
		out += CUSTOM_B64_ALPHABET[b2 & 0x3F];
	}
	return out;
}

static std::vector<uint8_t> xencodeBytes(const String &msg, const String &token) {
	if (msg.length() == 0) {
		return std::vector<uint8_t>();
	}
	std::vector<uint8_t> msgBytes;
	msgBytes.reserve(msg.length());
	for (size_t i = 0; i < msg.length(); i++) {
		msgBytes.push_back(static_cast<uint8_t>(msg[i]));
	}

	std::vector<uint8_t> keyBytes;
	keyBytes.reserve(token.length());
	for (size_t i = 0; i < token.length(); i++) {
		keyBytes.push_back(static_cast<uint8_t>(token[i]));
	}

	std::vector<uint32_t> v = sencodeBytes(msgBytes, true);
	std::vector<uint32_t> k = sencodeBytes(keyBytes, false);
	while (k.size() < 4) {
		k.push_back(0);
	}

	int n = static_cast<int>(v.size()) - 1;
	uint32_t z = v[n];
	uint32_t y;
	uint32_t d = 0;
	int q = static_cast<int>(6 + 52 / (n + 1));

	while (q-- > 0) {
		d = d + XXTEA_DELTA;
		uint32_t e = (d >> 2) & 3;
		for (int p = 0; p < n; p++) {
			y = v[p + 1];
			uint32_t m = ((z >> 5) ^ (y << 2));
			m += (((y >> 3) ^ (z << 4)) ^ (d ^ y));
			m += (k[(p & 3) ^ e] ^ z);
			v[p] += m;
			z = v[p];
		}
		y = v[0];
		uint32_t m = ((z >> 5) ^ (y << 2));
		m += (((y >> 3) ^ (z << 4)) ^ (d ^ y));
		m += (k[(n & 3) ^ e] ^ z);
		v[n] += m;
		z = v[n];
	}

	return lencodeBytes(v, false);
}

static bool extractAcId(const String &text, String &acIdOut) {
	const String marker1 = "ac_id=";
	int p = text.indexOf(marker1);
	if (p >= 0) {
		int s = p + marker1.length();
		String id;
		while (s < text.length()) {
			char c = text[s];
			if (c < '0' || c > '9') {
				break;
			}
			id += c;
			s++;
		}
		if (id.length() > 0) {
			acIdOut = id;
			return true;
		}
	}

	const String marker2 = "\"acid\":\"";
	p = text.indexOf(marker2);
	if (p >= 0) {
		int s = p + marker2.length();
		int e = text.indexOf('"', s);
		if (e > s) {
			String id = text.substring(s, e);
			id.trim();
			if (id.length() > 0) {
				acIdOut = id;
				return true;
			}
		}
	}

	return false;
}

static String detectAcIdFromNetwork() {
	String body;
	String acId;

	if (httpGETPlain("http://www.msftconnecttest.com/redirect", body, 6000) && extractAcId(body, acId)) {
		Serial.print("[ac_id] detected from msftconnecttest: ");
		Serial.println(acId);
		return acId;
	}

	body = "";
	if (httpGETPlain("http://www.baidu.com", body, 6000) && extractAcId(body, acId)) {
		Serial.print("[ac_id] detected from baidu redirect: ");
		Serial.println(acId);
		return acId;
	}

	body = "";
	if (httpGET(String(SRUN_BASE) + "/srun_portal_pc?theme=pro", body, 8000) && extractAcId(body, acId)) {
		Serial.print("[ac_id] detected from portal page: ");
		Serial.println(acId);
		return acId;
	}

	Serial.println("[ac_id] detect failed, fallback to configured SRUN_AC_ID");
	return String();
}

static String buildLoginUsername(const String &operatorSuffix) {
	String username = String(SRUN_USERNAME);
	username.trim();
	if (username.indexOf('@') >= 0) {
		return username;
	}

	String suffix = operatorSuffix;
	suffix.trim();
	if (suffix.length() == 0) {
		return username;
	}
	if (suffix[0] == '@') {
		suffix.remove(0, 1);
	}
	if (suffix.length() == 0) {
		return username;
	}
	return username + "@" + suffix;
}

static String resolveOperatorSuffix(size_t attemptIndex) {
	String configured = String(SRUN_OPERATOR_SUFFIX);
	configured.trim();
	configured.toLowerCase();
	if (configured != "auto") {
		return configured;
	}
	const size_t n = sizeof(kOperatorSuffixCandidates) / sizeof(kOperatorSuffixCandidates[0]);
	return String(kOperatorSuffixCandidates[attemptIndex % n]);
}

static bool getChallenge(String &tokenOut, String &ipOut, String &serverTimeOut, const String &loginUsername, const String &timeParam) {
	String ipParam = String(SRUN_IP_OVERRIDE);
	String cb = "sdu";
	String referer = String(SRUN_BASE) + "/srun_portal_pc?ac_id=" + String(SRUN_AC_ID) + "&theme=pro";

	String url = String(SRUN_BASE) + "/cgi-bin/get_challenge?callback=" + cb +
						"&username=" + urlEncode(loginUsername) +
						"&ip=" + urlEncode(ipParam) +
						"&_=" + timeParam;

	String body;
	if (!httpGETWithReferer(url, referer, body, 10000)) {
		Serial.println("[challenge] HTTP failed");
		return false;
	}
	Serial.println("[challenge] response:");
	Serial.println(body);

	String json;
	if (!parseJSONP(body, json)) {
		Serial.println("[challenge] JSONP parse failed");
		return false;
	}

	if (!extractJsonStringField(json, "challenge", tokenOut)) {
		Serial.println("[challenge] no challenge field");
		return false;
	}

	serverTimeOut = "";
	extractJsonNumberField(json, "st", serverTimeOut);
	if (SRUN_DEBUG_PARAMS) {
		Serial.print("[challenge] st=");
		Serial.println(serverTimeOut);
	}

	if (ipParam.length() > 0) {
		ipOut = ipParam;
	} else if (!extractJsonStringField(json, "client_ip", ipOut)) {
		extractJsonStringField(json, "online_ip", ipOut);
	}

	return ipOut.length() > 0;
}

static bool doLogin(const String &token, const String &ip, const String &acId, const String &loginUsername, const String &timeParam) {
	const String n = "200";
	const String type = "1";
	const String os = "Windows 10";
	const String name = "Windows";

	String hmd5 = hmacMd5Hex(token, String(SRUN_PASSWORD));
	String password = "{MD5}" + hmd5;

	String infoJson = "{\"username\":\"" + loginUsername + "\"," +
							"\"password\":\"" + String(SRUN_PASSWORD) + "\"," +
							"\"ip\":\"" + ip + "\"," +
							"\"acid\":" + acId + "," +
							"\"enc_ver\":\"srun_bx1\"}";
	String info = "{SRBX1}" + customBase64(xencodeBytes(infoJson, token));

	String chksumSrc = token + loginUsername + token + hmd5 + token + acId +
							 token + ip + token + n + token + type + token + info;
	String chksum = sha1Hex(chksumSrc);

	if (SRUN_DEBUG_PARAMS) {
		Serial.println("[debug] infoJson:");
		Serial.println(infoJson);
		Serial.println("[debug] info:");
		Serial.println(info);
		Serial.println("[debug] chksum:");
		Serial.println(chksum);
	}

	String cb = "sdu";
	String referer = String(SRUN_BASE) + "/srun_portal_pc?ac_id=" + acId + "&theme=pro";

	String loginUrl = String(SRUN_BASE) + String(SRUN_LOGIN_PATH) +
						"?callback=" + cb +
						"&action=login" +
						"&username=" + urlEncode(loginUsername) +
						"&password=" + urlEncode(password) +
						"&ip=" + urlEncode(ip) +
						"&ac_id=" + urlEncode(acId) +
						"&n=" + n +
						"&type=" + type +
						"&os=" + urlEncode(os) +
						"&name=" + urlEncode(name) +
						"&double_stack=0" +
						"&info=" + urlEncode(info) +
						"&chksum=" + chksum +
						"&_=" + timeParam;

	Serial.println("[login] request URL:");
	Serial.println(loginUrl);
	Serial.print("[login] trying ac_id=");
	Serial.println(acId);

	String body;
	if (!httpGETWithReferer(loginUrl, referer, body, 12000)) {
		Serial.println("[login] HTTP failed");
		return false;
	}

	Serial.println("[login] response:");
	Serial.println(body);

	String json;
	if (!parseJSONP(body, json)) {
		return false;
	}

	String error;
	if (extractJsonStringField(json, "error", error)) {
		if (error == "ok") {
			return true;
		}
		if (error == "auth_info_error") {
			Serial.println("[hint] auth_info_error: username/password/operator suffix may be wrong");
		}
		if (error == "speed_limit_error") {
			Serial.println("[hint] speed_limit_error: too many login attempts in short time");
		}
		if (error == "ip_locked" || error == "challenge_error") {
			Serial.println("[login] retryable server error");
		}
	}

	return json.indexOf("\"res\":\"ok\"") >= 0 || json.indexOf("\"suc_msg\"") >= 0;
}

static bool probeInternetByDNS(IPAddress &ipOut) {
	ipOut = IPAddress();
	return WiFi.hostByName("www.baidu.com", ipOut) == 1;
}

static bool probeInternetByHTTP204(int &codeOut) {
	codeOut = -1;
	WiFiClient client;
	HTTPClient http;
	http.setTimeout(8000);
	http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
	if (!http.begin(client, "http://connectivitycheck.gstatic.com/generate_204")) {
		return false;
	}
	http.addHeader("User-Agent", "Mozilla/5.0");
	codeOut = http.GET();
	http.end();
	return codeOut == 204;
}

static void runPostLoginProbe() {
	Serial.println("[probe] running post-login reachability checks...");

	IPAddress dnsIp;
	if (probeInternetByDNS(dnsIp)) {
		Serial.print("[probe] DNS resolve ok: www.baidu.com -> ");
		Serial.println(dnsIp);
	} else {
		Serial.println("[probe] DNS resolve failed");
	}

	int code = -1;
	if (probeInternetByHTTP204(code)) {
		Serial.println("[probe] HTTP204 check ok (internet reachable)");
	} else {
		Serial.print("[probe] HTTP204 check failed, code=");
		Serial.println(code);
	}
}

void setup() {
	Serial.begin(115200);
	delay(500);
	randomSeed(esp_random());
	gTls.setInsecure();
	Serial.println("[wifi-monitor] commands: wifi on | wifi off | wifi status | wifi scan | wifi reconnect");

	if (!connectWiFi()) {
		return;
	}

	gDetectedAcId = detectAcIdFromNetwork();
	if (gDetectedAcId.length() == 0) {
		gDetectedAcId = String(SRUN_AC_ID);
	}
	Serial.print("[ac_id] using ");
	Serial.println(gDetectedAcId);
	prefetchPortalPage(gDetectedAcId);

	const int maxAttempts = 5;
	for (int i = 0; i < maxAttempts; i++) {
		Serial.printf("\n=== Srun attempt %d/%d ===\n", i + 1, maxAttempts);
		String timeParam = String((uint32_t)max(1L, (long)(time(nullptr) - 2)));
		if (timeParam == "1") {
			timeParam = String(millis() / 1000);
		}
		String selectedSuffix = resolveOperatorSuffix(static_cast<size_t>(i));
		String loginUsername = buildLoginUsername(selectedSuffix);
		String acId = gDetectedAcId.length() > 0 ? gDetectedAcId : String(SRUN_AC_ID);
		Serial.print("[login] username=");
		Serial.println(loginUsername);
		Serial.print("[login] ac_id=");
		Serial.println(acId);

		String token;
		String clientIp;
		String serverTime;
		if (!getChallenge(token, clientIp, serverTime, loginUsername, timeParam)) {
			Serial.println("[login] get challenge failed");
			delay(1000);
			continue;
		}

		if (serverTime.length() > 0) {
			timeParam = serverTime;
		}

		Serial.print("[login] challenge=");
		Serial.println(token);
		Serial.print("[login] ip=");
		Serial.println(clientIp);

		if (doLogin(token, clientIp, acId, loginUsername, timeParam)) {
			Serial.print("[login] success with username=");
			Serial.println(loginUsername);
			runPostLoginProbe();
			return;
		}

		Serial.println("[login] failed, retrying next candidate...");
		delay(1000);
	}

	Serial.println("[login] all auth attempts failed");
}

void loop() {
	handleSerialCommand();

	if (gWifiStatusMonitorEnabled && (millis() - gLastWifiStatusPrintMs >= WIFI_STATUS_PRINT_INTERVAL_MS)) {
		gLastWifiStatusPrintMs = millis();
		printWiFiStatusOnce();
	}

	delay(200);
}
