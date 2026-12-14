# AEGIS ESP32 경고 장치

Olimex ESP32-POE-ISO 기반의 유선 경고 장치 펌웨어다. 폐쇄 LAN에서 MQTT 경고를
수신해 LED와 능동 부저를 제어한다. Jetson 추론과 맥북 서버는 별도 저장소에서 관리한다.

## 구성

| 경로 | 역할 |
|---|---|
| `main/` | ESP-IDF 앱 시작과 경보 태스크 |
| `components/aegis_config/` | 고정 IP, MQTT, GPIO, 타이밍 설정 |
| `components/aegis_eth/` | ESP32-POE-ISO RMII 이더넷 |
| `components/aegis_mqtt/` | MQTT 연결·재연결·상태 보고 |
| `components/aegis_alarm/` | 경보 패턴, 중복 메시지 처리, 비상정지 |
| `components/aegis_output/` | LED·부저 GPIO 출력 |
| `components/aegis_common/` | 공통 시간·문자열 유틸리티 |
| `CONTRACT.md` | ESP32 MQTT 인터페이스 요약 |

## 네트워크

- ESP32: `192.168.0.50/24` (기본: 카메라·Jetson USB LAN)
- MQTT 브로커(맥북 en9): `192.168.0.100:1883`
- 게이트웨이: 없음 (`0.0.0.0`)
- 구독: `aegis/alert` (QoS 1)
- 상태 발행: `aegis/device/status` (10초 주기)

ESP32를 일반 Wi-Fi/en0에 물리면 `components/aegis_config/aegis_config.h`에서 ESP32
주소를 빈 `192.168.1.x` 주소로, 브로커를 `mqtt://192.168.1.3:1883`으로 바꾼다.

## 경보 메시지

```json
{
  "event_id": "EV-20260814-0231",
  "type": "zone_intrusion",
  "level": 2,
  "zone_id": "forklift_lane",
  "duration_s": 5,
  "repeat": false
}
```

`level: 3`과 `fall`은 연속 부저로 동작한다. QoS 1 중복 메시지는 동일한
`event_id`로 판별하여 점멸 위상을 유지한 채 지속 시간만 연장한다.

## 빌드

ESP-IDF 5.5 환경(5.3 이상 호환)을 활성화한 뒤 실행한다.

```powershell
idf.py build
idf.py -p COM4 flash monitor
```

실물 배선과 장치 ID, IP, 브로커 주소는
`components/aegis_config/aegis_config.h`에서 변경한다.

> GPIO32는 LED, GPIO33은 능동 부저, GPIO34는 외부 10kΩ 풀업을 사용하는
> 비상정지 버튼이다. LED·부저 부하가 ESP32 GPIO 허용 전류를 넘으면 트랜지스터
> 드라이버를 사용해야 한다.

비상정지 버튼은 **지금 울리는 경고만** 끈다. 끈 뒤 5초(`MANUAL_INHIBIT_MS`) 동안은 같은
`event_id` 의 QoS 1 중복 수신만 무시하고, 다른 `event_id` 의 새 경고(쓰러짐 포함)는 바로
울린다. 서버는 위반이 계속되면 같은 `event_id` 로 `cooldown_s`(기본 30초)마다 재경고하는데,
이것도 울려야 하므로 `MANUAL_INHIBIT_MS` 는 `cooldown_s` 보다 충분히 짧게 둔다.
경고가 없을 때 버튼을 눌러도 아무것도 억제하지 않는다.

교체한 능동 부저는 SIG/IO가 HIGH일 때 울리도록 설정했다
(`BUZZER_ACTIVE_HIGH = 1`). 반대 동작을 하는 모듈이면 값을 `0`으로 바꾼 뒤 다시
플래시한다. 수동 부저라면 PWM 구동이 필요하므로 이 설정만으로는 소리가 나지 않는다.
