

# 08_04 センサ処理設計

## 1. 目的・対象範囲

本書では、Raspberry Pi 4B上で動作するSensor Processの設計を定義する。

対象は以下とする。

- `Dht11Sensor`
- Sensor Processの`main.cpp`

DHT11から温度・湿度を取得し、`SensorData`を生成してMessage Queueへ送信するまでの処理を対象とする。

## 2. 対象ファイルとクラス構成

### 2.1 対象ファイル

```text
include/
├── common/
│   └── SensorData.h
└── sensor/
    └── Dht11Sensor.h

src/
└── sensor/
    ├── main.cpp
    └── Dht11Sensor.cpp
```

### 2.2 処理の役割分担

| 対象 | 役割 |
|---|---|
| `Dht11Sensor` | GPIOを使用したDHT11の初期化・読み取り・終了処理 |
| `main.cpp` | センサ取得周期、リトライ、SensorData生成、Queue送信、終了制御 |
| `SensorData` | 温度・湿度・取得時刻・識別番号の保持 |
| `SensorDataMessageQueue` | POSIX Message Queueへのデータ送信 |

Sensor ProcessからHTTP通信やCloudflareへの通信は行わない。

## 3. Dht11Sensorの設計

### 3.1 クラスの責務

`Dht11Sensor`は、DHT11のGPIO操作とデータ読み取りを担当する。

Sensor Processは、GPIOの操作やDHT11の通信手順を直接扱わず、`initialize()`と`read()`を使用する。

### 3.2 メンバ変数

| メンバ | 型 | 用途 |
|---|---|---|
| `m_gpioPin` | `unsigned int` | BCM GPIO番号 |
| `m_gpioHandle` | `int` | lgpioのGPIOチップハンドル |
| `m_gpioClaimed` | `bool` | GPIO確保状態 |

初期値は以下とする。

- `m_gpioPin`：コンストラクタ引数
- `m_gpioHandle`：`-1`
- `m_gpioClaimed`：`false`

### 3.3 コンストラクタ・デストラクタ

```cpp
explicit Dht11Sensor(unsigned int gpioPin);
~Dht11Sensor();
```

**コンストラクタ**

- 使用するBCM GPIO番号を受け取る。
- GPIOチップハンドルを未取得状態にする。
- GPIOを未確保状態にする。

**デストラクタ**

- GPIOを確保している場合は解放する。
- GPIOチップハンドルが有効な場合は閉じる。

### 3.4 public関数

| 関数 | 戻り値 | 処理 |
|---|---|---|
| `bool initialize()` | `true` / `false` | GPIOチップを開き、初期化する |
| `bool read(float& temperature, float& humidity)` | `true` / `false` | 温度・湿度を取得する |

`read()`は読み取りとデータ検証に成功した場合だけ`true`を返す。失敗時は`false`を返す。

### 3.5 private関数

| 関数 | 戻り値 | 処理 |
|---|---|---|
| `bool configureOutput(int initialValue)` | `true` / `false` | GPIOを出力として確保する |
| `bool configureInput()` | `true` / `false` | GPIOを入力として確保する |
| `void releaseGpio()` | なし | 確保中のGPIOを解放する |
| `bool readRawData(std::uint8_t data[5])` | `true` / `false` | DHT11から40bitを取得する |
| `bool checkChecksum(const std::uint8_t data[5]) const` | `true` / `false` | チェックサムを検証する |

### 3.6 使用ライブラリ・API

| ライブラリ/API | 用途 |
|---|---|
| `lgpio.h` | GPIOチップのオープン、GPIO確保・読み取り・解放 |
| `std::chrono` | 待機時間の指定 |
| `std::thread` | `sleep_for()`による待機 |
| `clock_gettime()` | GPIO状態変化の計測時刻取得 |
| `CLOCK_MONOTONIC` | 経過時間計測用の単調増加時計 |
| `std::vector` | GPIO状態変化とパルス幅の保持 |

GPIOチップは`lgGpiochipOpen(0)`で開く。使用するGPIO番号はBCM GPIO14とする。

## 4. DHT11の読み取り処理

### 4.1 初期化

`initialize()`では以下の順序で処理する。

1. `lgGpiochipOpen(0)`でGPIOチップ0を開く。
2. GPIO14を出力として確保し、HIGHを出力する。
3. 100ミリ秒待機する。
4. GPIOを解放する。
5. 初期化成功を返す。

GPIOチップのオープンまたはGPIO確保に失敗した場合は`false`を返す。

### 4.2 データ読み取り

`readRawData()`では以下の順序で処理する。

1. 出力引数の5バイトを0で初期化する。
2. GPIO14を出力LOWに設定する。
3. LOWを18ミリ秒保持する。
4. GPIOを解放する。
5. GPIO14を入力として確保する。
6. GPIOの状態変化を最大250ミリ秒監視する。
7. 状態変化の時刻を`CLOCK_MONOTONIC`で記録する。
8. HIGHパルスの幅を計算する。
9. 40個以上のHIGHパルスから末尾40個を使用して5バイトに変換する。
10. 正常に取得できた場合は`true`を返す。

状態変化の記録数が不足した場合、GPIO読み取りに失敗した場合、またはHIGHパルスが40個未満の場合は`false`を返す。

### 4.3 ビット判定

HIGHパルス幅によってビット値を判定する。

| HIGHパルス幅 | 判定 |
|---|---|
| 40マイクロ秒以下 | `0` |
| 40マイクロ秒超過 | `1` |

40bitを上位ビットから順に5バイトへ格納する。

### 4.4 チェックサム

取得した5バイトのうち、先頭4バイトを加算し、下位8bitをチェックサム値とする。

```text
checksum = (data[0] + data[1] + data[2] + data[3]) & 0xFF
```

計算値と`data[4]`が一致しない場合は読み取り失敗とする。

### 4.5 温度・湿度の変換

DHT11の受信データを以下の形式として扱う。

| 配列 | 内容 |
|---|---|
| `data[0]` | 湿度整数部 |
| `data[1]` | 湿度小数部 |
| `data[2]` | 温度整数部 |
| `data[3]` | 温度小数部 |
| `data[4]` | チェックサム |

変換式は以下とする。

```text
humidity = data[0] + data[1] / 10.0
temperature = data[2] + data[3] / 10.0
```

変換後に以下の範囲を確認する。

| 項目 | 許容範囲 |
|---|---|
| temperature | -40.0～80.0 ℃ |
| humidity | 0.0～100.0 %RH |

範囲外の場合は読み取り失敗とする。

## 5. Sensor Processの設計

### 5.1 定数

`main.cpp`では以下の定数を使用する。

| 定数 | 値 | 用途 |
|---|---:|---|
| `DHT11_GPIO` | `14` | BCM GPIO番号 |
| `SENSOR_INTERVAL_SECONDS` | `5` | 取得処理終了後の待機時間 |
| `SENSOR_READ_RETRY_COUNT` | `3` | センサ読み取りの最大試行回数 |
| Queue名 | `/raspberry_pi_edge_iot_sensor_data` | 送信先Message Queue |

### 5.2 main.cpp内の関数

| 関数 | 戻り値 | 処理 |
|---|---|---|
| `signalHandler(int signalNumber)` | `void` | SIGINT／SIGTERMによる終了要求を設定 |
| `getCurrentUnixTime()` | `std::int64_t` | 現在のUnix時刻を秒単位で取得 |
| `readSensorData(Dht11Sensor& sensor, double& temperature, double& humidity)` | `bool` | 最大3回のセンサ読み取りを実行 |

これらは`main.cpp`内で使用する関数とする。

### 5.3 シグナル処理

Sensor Processは起動時に以下のシグナルハンドラーを登録する。

- `SIGINT`
- `SIGTERM`

受信時は終了要求フラグ`g_shutdownRequested`を`1`にする。

シグナルハンドラー内では、GPIOやMessage Queueの解放などの終了処理を行わない。終了処理はメインループを抜けた後に実施する。

### 5.4 起動処理

Sensor Processの起動時は以下の順序で処理する。

1. SIGINT／SIGTERMのハンドラーを登録する。
2. `Dht11Sensor`オブジェクトを生成する。
3. `Dht11Sensor::initialize()`を実行する。
4. `SensorDataMessageQueue`オブジェクトを生成する。
5. Queueを作成またはオープンする。
6. `data_id`を初期値`1`に設定する。
7. センサ取得ループを開始する。

DHT11の初期化またはMessage Queueの初期化に失敗した場合は、エラーログを出力して異常終了する。

### 5.5 センサ読み取り

`readSensorData()`は`Dht11Sensor::read()`を最大3回実行する。

読み取りに失敗した場合は試行回数をログ出力する。次の試行がある場合は500ミリ秒待機して再試行する。

3回すべて失敗した場合は`false`を返す。

読み取りに成功した場合は、取得した`float`型の温度・湿度を`double`型へ変換して呼び出し元に返す。

## 6. SensorData生成とMessage Queue送信

### 6.1 SensorData生成

センサ読み取りに成功した場合、`SensorData`を生成する。

設定項目は以下のとおり。

| メンバ | 設定値 |
|---|---|
| `temperature` | DHT11から取得した温度 |
| `humidity` | DHT11から取得した湿度 |
| `timestamp` | `std::time(nullptr)`で取得したUTC Unix秒 |
| `data_id` | Sensor Processが管理する識別番号 |

`timestamp`はセンサ読み取り成功後、SensorData生成時に設定する。

### 6.2 data_idの採番

`data_id`はSensor Processが管理する。

- 初期値は`1`とする。
- SensorDataを生成する際に現在の値を設定する。
- 設定後、次回用に値を1増加させる。
- Message Queue送信やHTTP再送の際に新しい値を生成しない。

Message Queue送信に失敗した場合も、生成済みの`data_id`は消費したものとして扱う。

`data_id`の最大値は、08_03で定めたJSON数値の安全な整数範囲に従う。上限到達時の処理と、プロセス再起動後の採番方法は未確定事項とする。

### 6.3 Message Queue送信

SensorDataの生成後、`SensorDataMessageQueue::send()`でQueueへ送信する。

送信に成功した場合は次の取得周期へ進む。

送信に失敗した場合はエラーログを出力し、Sensor Process自体は停止せず次の取得周期へ進む。

Queue送信時に無期限の待機は行わない。

### 6.4 センサ取得周期

センサ読み取り・データ生成・Queue送信の処理終了後、5秒間待機する。

```text
センサ読み取り
      ↓
SensorData生成
      ↓
Message Queue送信
      ↓
5秒待機
      ↓
次のセンサ読み取り
```

したがって、読み取り開始時刻の間隔は厳密な5秒ではなく、前回処理に要した時間を加えた間隔となる。

待機は1秒単位で行い、各待機前に終了要求を確認する。終了要求が設定されていれば待機を打ち切る。

## 7. エラー処理・終了処理

### 7.1 センサ読み取り失敗

3回の読み取りがすべて失敗した場合は、その周期のSensorDataを生成しない。

エラーログを出力し、次の取得周期へ進む。Sensor Processは終了しない。

### 7.2 Message Queue送信失敗

Queue送信に失敗した場合は、エラーログを出力する。

失敗したSensorDataは再送せず、次の取得周期へ進む。Queueが満杯の場合も同様とする。

### 7.3 正常終了

SIGINTまたはSIGTERMを受信した場合、メインループを終了する。

終了時は以下の処理を行う。

1. Message Queueのハンドルを`close()`で閉じる。
2. `Dht11Sensor`のデストラクタでGPIOを解放する。
3. GPIOチップハンドルを閉じる。
4. プロセスを終了する。

GPIOの解放とGPIOチップハンドルのクローズは、`Dht11Sensor`のデストラクタで実施する。

### 7.4 異常終了

DHT11初期化またはMessage Queue初期化に失敗した場合は、エラーログを出力して終了コード`1`で終了する。

C++オブジェクトのデストラクタによって、生成済みオブジェクトのリソースを解放する。

## 8. 上位設計・後続設計との対応

本書は以下の設計を具体化する。

- `03_software_architecture.md`
  - Sensor Process
  - DHT11
  - プロセス分離
- `04_data_ipc_communication.md`
  - SensorData
  - Message Queue
- `05_operation_recovery.md`
  - センサ読み取り失敗時の継続動作
- `08_03_data_design.md`
  - SensorDataのデータ型
  - `data_id`と`timestamp`の生成・変更禁止ルール
- `08_05_ipc.md`
  - SensorDataのQueue送信
- `08_08_error_retry.md`
  - エラー・リトライの共通方針

