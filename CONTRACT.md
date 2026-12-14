# AEGIS ESP32 MQTT 계약

서버 인수인계 기준의 ESP32 경고 장치 MQTT 계약이다. 원본 명세는 서버 저장소의
`docs/AEGIS_API명세서.md` §3 및 `packages/contracts/src/aegis_contracts/mqtt.py`다.

기본 배치는 카메라·Jetson USB LAN(`192.168.0.0/24`)이며, 브로커는 맥북 en9의
`192.168.0.100:1883`이다. 인증은 사용하지 않는다.

ESP32를 맥북 일반 Wi-Fi/en0(`192.168.1.0/24`)에 연결할 때는 펌웨어의 브로커 주소를
`192.168.1.3:1883`으로, ESP32 고정 IP를 사용하지 않는 `192.168.1.x` 주소로 바꾼다.

## 서버 → ESP32: `aegis/alert`

QoS 1로 수신한다.

```json
{
  "event_id": "EV-20260814-0231",
  "type": "no_helmet",
  "level": 2,
  "zone_id": "forklift_lane",
  "duration_s": 5,
  "repeat": false
}
```

`level`은 1(LED만), 2(경고), 3(연속 부저)이다. `type`은 `fall`,
`proximity`, `zone_intrusion`, `no_helmet`, `manual`을 지원한다. 알 수 없는
`type`은 무시하지 않고 `level` 기본 패턴으로 경고한다.

QoS 1 중복 전달로 동일한 `event_id`가 오면, ESP32는 경보의 남은 시간만 연장하고
점멸·부저 위상은 재시작하지 않는다.

## ESP32 → 서버: `aegis/device/status`

10초 주기로 QoS 0으로 발행한다.

```json
{
  "device": "esp32-01",
  "online": true,
  "uptime_s": 84210,
  "last_alert": null
}
```

현재 펌웨어는 NTP를 사용하지 않으므로 `last_alert`는 항상 `null`이다.

## LWT

비정상 연결 종료 시 브로커가 아래 페이로드를 QoS 1, retain false로 같은 상태 토픽에
발행한다.

```json
{
  "device": "esp32-01",
  "online": false,
  "uptime_s": 0,
  "last_alert": null
}
```
