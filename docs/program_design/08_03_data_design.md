# 08_03 プログラム設計：データ設計

## 1. 目的・対象範囲

本書では、Raspberry Pi 4B Edge IoT Systemで使用するデータ構造と、各構成要素間でのデータの受け渡し方法を定義する。

対象は以下とする。

- SensorDataの構造
- temperature、humidity、timestamp、data_idの意味と型
- POSIX Message Queueで受け渡すデータ
- Cloudflare Workerへ送信するJSON
- Cloudflare D1へ保存するデータ
- データの重複判定方法

本書では、Sensor Processで生成したSensorDataがCloudflare D1へ保存されるまで、各データ項目の意味と値を維持することを基本とする。

## 2. SensorDataの構造と型

### 2.1 SensorDataの役割

`SensorData`は、1回のセンサ取得で得られた温度・湿度と、そのデータを識別するための情報をまとめて保持する構造体である。

Sensor ProcessとCommunication Processの間で共通して使用する。

### 2.2 構造体定義

`SensorData`は以下のメンバーを持つ。

```cpp
struct SensorData
{
    double temperature;
    double humidity;
    std::int64_t timestamp;
    std::uint64_t data_id;
};
```

定義ファイルは以下とする。

`include/common/SensorData.h`

各メンバーの型と用途は次のとおり。

| メンバー | C++型 | 用途 |
|---|---|---|
| temperature | `double` | 温度 |
| humidity | `double` | 相対湿度 |
| timestamp | `std::int64_t` | センサ取得時刻 |
| data_id | `std::uint64_t` | SensorDataの識別ID |

### 2.3 データの受け渡し

SensorDataは、Sensor Processで生成し、POSIX Message Queueを通じてCommunication Processへ渡す。

Communication Processは受信したSensorDataをCloudflareClientへ渡す。

各構成要素は、データ項目の意味を変更しない。

## 3. 各データ項目の意味・生成ルール

### 3.1 temperature

| 項目 | 内容 |
|---|---|
| 意味 | DHT11から取得した温度 |
| 型 | `double` |
| 単位 | ℃ |
| 有効桁 | 小数第1位 |

Dht11Sensorが取得した温度をSensor ProcessがSensorDataへ設定する。

例：

```text
25.4
26.1
27.0
```

温度はSensor Processで設定した後、Communication ProcessおよびCloudflareClientでは変更しない。

### 3.2 humidity

| 項目 | 内容 |
|---|---|
| 意味 | DHT11から取得した相対湿度 |
| 型 | `double` |
| 単位 | %RH |
| 有効桁 | 小数第1位 |

Dht11Sensorが取得した湿度をSensor ProcessがSensorDataへ設定する。

例：

```text
60.0
61.5
64.0
```

湿度はSensor Processで設定した後、Communication ProcessおよびCloudflareClientでは変更しない。

### 3.3 timestamp

| 項目 | 内容 |
|---|---|
| 意味 | センサ値を取得した時刻 |
| 型 | `std::int64_t` |
| 単位 | Unix time seconds |
| 時刻基準 | UTC |

timestampは、センサ値を取得した時刻を表す。

通信開始時刻やCloudflare Workerの受信時刻ではない。

Sensor Processがセンサ値を取得した後、SensorDataを生成する際に設定する。

処理の概念的な順序は以下とする。

```text
DHT11読み取り
    ↓
現在時刻取得
    ↓
SensorData生成
    ↓
timestamp設定
```

Communication ProcessおよびCloudflareClientではtimestampを変更しない。

Unix time secondsは、1970年1月1日00:00:00 UTCからの経過秒数とする。

JSONへ変換する際には整数値として扱い、JavaScriptで安全に扱える範囲内であることを確認する。

### 3.4 data_id

| 項目 | 内容 |
|---|---|
| 意味 | SensorDataを識別するID |
| 型 | `std::uint64_t` |
| 生成場所 | Sensor Process |

data_idはSensor Processで生成する。

Communication ProcessおよびCloudflareClientでは、新しいdata_idを生成したり、受信した値を変更したりしない。

同一SensorDataの通信リトライでは、最初に生成したdata_idをそのまま使用する。

### 3.5 data_idの数値範囲

C++の`std::uint64_t`は、符号なし64ビット整数である。

一方、JSONを受信するCloudflare WorkerではJavaScriptのNumberとして数値を扱う。

JavaScriptのNumberで整数精度を保証できる範囲は以下である。

```text
0 ～ 9007199254740991
```

これは `Number.MAX_SAFE_INTEGER`、すなわち \(2^{53}-1\) に相当する。

そのため、本システムではdata_idの使用範囲を以下に制限する。

```text
0 ～ 9007199254740991
```

C++側の型は`std::uint64_t`を維持するが、実際に生成・送信する値は上記の範囲を超えてはならない。

Cloudflare Workerでは、受信したdata_idについて安全な整数であることを検証する。

D1のINTEGERも符号付き64ビット整数であるため、上記の範囲内であれば保存可能である。

### 3.6 data_idの採番と再起動時の扱い

data_idはSensor Processが生成する。

ただし、Sensor Processの再起動時に採番をどのように継続するかは、現時点では未確定とする。

未確定事項：

- Sensor Process起動時の初期値
- 再起動前の採番値を引き継ぐか
- 再起動後に採番値を初期化するか
- 採番値の永続保存が必要か

この方針は、Sensor Processの詳細設計で確定する。

なお、data_idとtimestampの複合キーを使用する場合でも、再起動後に同じdata_idと同じtimestampが生成されればキーが衝突する可能性がある。

そのため、再起動時の採番方式は複合キーの設計と合わせて決定する。

## 4. Message Queueでのデータ形式

### 4.1 受け渡すデータ

Sensor ProcessとCommunication Processの間では、SensorDataを1メッセージとして受け渡す。

```text
Sensor Process
      |
      | SensorData
      v
POSIX Message Queue
      |
      | SensorData
      v
Communication Process
```

Message Queueで受け渡すメンバーは以下の4項目とする。

```text
temperature
humidity
timestamp
data_id
```

### 4.2 メッセージサイズ

POSIX Message Queueでは、SensorData構造体のメモリ内容を1メッセージとして送受信する。

送信サイズは以下とする。

```cpp
sizeof(SensorData)
```

送信側と受信側では、同じSensorData定義を使用し、送受信サイズを一致させる。

構造体のパディングを含めたサイズを使用するため、メンバーの合計サイズを独自に計算して送信サイズを決めてはならない。

### 4.3 データの順序

Sensor Processは生成したSensorDataをMessage Queueへ順次送信する。

Communication ProcessはQueueから受信した順にデータを処理する。

ただし、通信リトライが発生した場合、後続データのSensor Process側での生成は継続する。

そのため、センサデータの生成順と、Cloudflare Workerへの送信完了順が必ず一致するとは限らない。

### 4.4 Queue通過時のデータ変更

Message Queueはデータの受け渡しを担当する。

Queueへの送信・受信時に、以下の値を変更しない。

- temperature
- humidity
- timestamp
- data_id

## 5. JSON・HTTP送信データ

### 5.1 JSON形式

Communication ProcessからCloudflare Workerへ送信するデータはJSON形式とする。

JSONの項目は以下の4項目とする。

```json
{
  "data_id": 1,
  "temperature": 25.4,
  "humidity": 60.0,
  "timestamp": 1750000000
}
```

### 5.2 SensorDataとJSONの対応

| SensorData | JSON | 内容 |
|---|---|---|
| `data_id` | `data_id` | データ識別ID |
| `temperature` | `temperature` | 温度 |
| `humidity` | `humidity` | 湿度 |
| `timestamp` | `timestamp` | センサ取得時刻 |

JSONへ変換する際に、各項目の意味を変更しない。

### 5.3 JSON変換の担当

JSONへの変換はCloudflareClientが担当する。

```text
Communication Process
        |
        | SensorData
        v
CloudflareClient
        |
        | JSON
        v
Cloudflare Worker
```

Communication ProcessはSensorDataをCloudflareClientへ渡す。

JSON文字列の生成処理はCloudflareClientに集約する。

### 5.4 JSONの数値ルール

JSONでは、各データを以下の型で表現する。

| 項目 | JSON上の型 | 制約 |
|---|---|---|
| data_id | number | 0以上の安全な整数 |
| temperature | number | 小数第1位を基本とする |
| humidity | number | 小数第1位を基本とする |
| timestamp | number | Unix time secondsの整数 |

data_idおよびtimestampは整数として送信する。

JavaScript側で整数精度が失われないよう、Workerではdata_idとtimestampに対して安全な整数であることを検証する。

data_idの上限は以下とする。

```text
9007199254740991
```

timestampについても、JavaScriptの安全な整数範囲を超える値は受け付けない。

また、timestampはD1のINTEGERに保存できる符号付き64ビット整数の範囲内でなければならない。

### 5.5 HTTP POST

Cloudflare Workerへのデータ送信にはHTTPSのHTTP POSTを使用する。

リクエストボディには、5.1で定義したJSONを設定する。

```text
Method: POST
Content-Type: application/json
Protocol: HTTPS
```

### 5.6 HTTPヘッダと認証情報

Cloudflare Workerへの通信では、共有シークレットを専用HTTPヘッダに設定する。

ヘッダ名：

```text
X-Edge-IoT-Shared-Secret
```

Raspberry Pi側では、以下の環境変数から共有シークレットを取得する。

```text
CLOUDFLARE_SHARED_SECRET
```

Cloudflare Worker側では、以下のSecretを使用する。

```text
EDGE_IOT_SHARED_SECRET
```

共有シークレットはSensorDataおよびJSONには含めない。

また、ソースコードやログに秘密値を直接記録しない。

## 6. D1の保存構造・複合キー

### 6.1 テーブル構造

Cloudflare D1では、センサデータを` sensor_data `テーブルに保存する。

テーブルのカラムは以下とする。

| カラム | 型 | 内容 |
|---|---|---|
| id | INTEGER | D1側のレコードID |
| data_id | INTEGER | Sensor Processが生成したデータID |
| temperature | REAL | 温度 |
| humidity | REAL | 湿度 |
| timestamp | INTEGER | センサ取得時刻 |

`id`はD1側で管理するレコードIDとする。

`data_id`はSensor Processが生成した値であり、D1側で新たに生成しない。

### 6.2 各カラムの保存値

| D1カラム | 保存する値 |
|---|---|
| id | D1側で採番した値 |
| data_id | JSONのdata_id |
| temperature | JSONのtemperature |
| humidity | JSONのhumidity |
| timestamp | JSONのtimestamp |

temperatureおよびhumidityはREALとして保存する。

data_idおよびtimestampはINTEGERとして保存する。

### 6.3 data_idの保存範囲

D1のINTEGERは符号付き64ビット整数である。

本システムではJSONの安全な整数範囲に合わせ、data_idを以下の範囲で扱う。

```text
0 ～ 9007199254740991
```

この範囲内であれば、JavaScriptのNumberで整数精度を維持でき、D1のINTEGERにも保存できる。

### 6.4 重複判定に使用するキー

SensorDataの重複判定には、以下の複合キーを使用する。

```text
(data_id, timestamp)
```

data_id単独では一意性を保証しない。

そのため、D1ではdata_idとtimestampの組み合わせに対して一意制約を設定する。

概念的なSQL定義：

```sql
UNIQUE (data_id, timestamp)
```

data_id単独にUNIQUE制約を設定してはならない。

### 6.5 複合キーを使用する理由

通信リトライでは、同一SensorDataがCloudflare Workerへ複数回到達する可能性がある。

このとき、同じdata_idとtimestampを持つデータは同一データとして扱う。

```text
初回送信
data_id  = 100
timestamp = 1750000000

リトライ
data_id  = 100
timestamp = 1750000000
```

この2つは同じ複合キーとなるため、D1へ重複保存しない。

一方、data_idが同じでもtimestampが異なる場合は、異なる複合キーとして扱う。

```text
data_id  = 100
timestamp = 1750000000

data_id  = 100
timestamp = 1750000005
```

### 6.6 重複データの処理

Cloudflare Workerは受信したdata_idとtimestampを使用してD1へ保存する。

複合キーが既に登録されている場合は、同一データの重複登録を行わない。

この処理により、HTTP Responseを受信できずに同じSensorDataを再送した場合でも、D1に同じデータが複数行登録されることを防ぐ。

複合キーの一意性はD1側のUNIQUE制約でも保証する。

Worker側の事前確認だけに依存せず、D1の制約によって同時実行時の重複登録も防止する。

### 6.7 idとdata_idの違い

D1には`id`と`data_id`が存在する。

| 項目 | 管理主体 | 用途 |
|---|---|---|
| id | D1 | D1内のレコード識別 |
| data_id | Sensor Process | SensorDataの識別 |

この2つは別の識別情報として扱う。

## 7. データ変更禁止・リトライ時の扱い

### 7.1 データ項目の生成・管理責任

各データ項目の生成・管理責任を以下とする。

| データ | 生成・設定する構成要素 | 以降の扱い |
|---|---|---|
| temperature | Sensor Process | 変更しない |
| humidity | Sensor Process | 変更しない |
| timestamp | Sensor Process | 変更しない |
| data_id | Sensor Process | 変更しない |
| id | D1 | D1が管理する |

### 7.2 SensorDataの完成条件

Message Queueへ送信する時点で、SensorDataの4項目がすべて設定されていなければならない。

```text
SensorData
├── temperature : 設定済み
├── humidity    : 設定済み
├── timestamp   : 設定済み
└── data_id     : 設定済み
```

未設定のSensorDataをQueueへ送信しない。

### 7.3 リトライ時のデータ

Communication ProcessがHTTP送信に失敗し、リトライする場合は、最初にQueueから受信したSensorDataをそのまま使用する。

リトライのたびにSensorDataを新しく生成してはならない。

以下の値はリトライ時も変更しない。

- data_id
- temperature
- humidity
- timestamp

```text
初回送信
    |
    | data_id = 100
    | timestamp = 1750000000
    v
通信失敗
    |
    v
同じSensorDataでリトライ
    |
    | data_id = 100
    | timestamp = 1750000000
    v
Cloudflare Worker
```

### 7.4 各構成要素の責任

| 構成要素 | データに対する責任 |
|---|---|
| Dht11Sensor | DHT11から温度・湿度を取得する |
| Sensor Process | SensorDataを生成し、timestampとdata_idを設定する |
| SensorDataMessageQueue | SensorDataをプロセス間で受け渡す |
| Communication Process | SensorDataを受信し、CloudflareClientへ渡す |
| CloudflareClient | SensorDataをJSONへ変換してHTTP POSTする |
| Cloudflare Worker | JSONの入力値を検証し、D1へ保存する |
| D1 | センサデータを永続保存する |

### 7.5 データと認証情報の分離

共有シークレットはSensorDataのメンバーに含めない。

SensorDataはセンサデータと識別情報のみを保持する。

共有シークレットは環境変数から取得し、HTTPヘッダに設定する。

## 8. 後続設計との対応

本書で定義したデータ構造とデータの扱いを、後続のプログラム設計で共通ルールとして使用する。

| 設計書 | 対応する内容 |
|---|---|
| 08_04_sensor.md | SensorDataの生成、temperature、humidity、timestamp、data_idの設定 |
| 08_05_ipc.md | SensorDataのMessage Queue送受信 |
| 08_06_communication.md | Communication ProcessでのSensorDataの受け渡し |
| 08_07_cloudflare_client.md | SensorDataからJSONへの変換、HTTP POST |
| 08_08_error_retry.md | リトライ時のSensorData維持、複合キーによる重複排除 |
| 08_09_process_flow.md | SensorDataが各プロセスを通過する処理順序 |
| 08_10_source_mapping.md | データ設計とC++ソースコードの対応 |

### 8.1 未確定事項

以下は後続設計で確定する。

- Sensor Process再起動時のdata_id採番方法
- data_idの採番値を永続化するかどうか
- 再起動時に複合キーが衝突しないための具体的な対策

これらはSensor Processの設計およびD1の重複排除方針と整合させて決定する。

### 8.2 本書の確定事項

以下は本書で定義する確定事項とする。

- SensorDataはtemperature、humidity、timestamp、data_idの4項目を持つ。
- timestampはUTC基準のUnix time secondsとする。
- data_idはSensor Processで生成する。
- data_idは`std::uint64_t`とするが、JSONで扱う値は`2^53-1`以下とする。
- SensorDataはPOSIX Message Queueで1メッセージとして受け渡す。
- Cloudflare WorkerへはJSON形式でHTTP POSTする。
- D1ではdata_idとtimestampの複合キーで重複を判定する。
- 同一SensorDataのリトライでは、4項目を変更しない。
- 共有シークレットはSensorDataに含めない。