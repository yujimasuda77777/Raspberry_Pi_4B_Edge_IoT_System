# 08_08 エラー・リトライ設計

## 1. 目的・対象範囲

本書では、Raspberry Pi Edge IoT Systemで発生するエラーへの対応と、通信時のリトライ処理を定義する。

対象は以下とする。

- Sensor Processのセンサー読み取り
- POSIX Message Queueの初期化・送受信
- Communication Processの初期化・受信
- Cloudflare WorkerへのHTTPS通信
- HTTPステータス判定
- 通信リトライ
- エラー発生時のデータの扱い

本書では、各処理のエラー時の動作と、プロセスを継続するか終了するかを明確にする。

## 2. エラー処理の基本方針

エラー発生時は、エラーの種類に応じて以下のいずれかを実施する。

1. 現在の処理を終了し、次の周期へ進む
2. 同じ処理を再試行する
3. 現在のデータを破棄して次のデータへ進む
4. プロセスを終了する

基本方針は以下とする。

| エラーの種類 | 基本動作 |
|---|---|
| センサー読み取り失敗 | 読み取りを再試行し、全失敗なら次周期へ進む |
| Queue送信失敗 | 現在のデータを破棄する |
| Queue初期化失敗 | 原則としてプロセスを終了する |
| Queue受信の割り込み | 終了要求を確認して受信処理へ戻る |
| Queue受信のその他のエラー | ログを出力して受信処理を継続する |
| HTTPS通信エラー | 最大3回リトライする |
| HTTP 4xx | リトライしない |
| HTTP 5xx | 最大3回リトライする |
| HTTP 2xx | 通信成功とする |

一時的なエラーによって、システム全体を停止させないことを基本とする。

ただし、プロセスの動作に必要な初期化に失敗した場合は、プロセスを終了する。

## 3. Sensor Processのエラー処理

### 3.1 センサー読み取りエラー

DHT11の読み取りに失敗した場合、最大3回まで読み取りを試みる。

再試行の間隔は500msとする。

| 試行 | 処理 |
|---|---|
| 1回目 | センサー読み取り |
| 2回目 | 500ms待機後に読み取り |
| 3回目 | 500ms待機後に読み取り |

3回すべて失敗した場合、その周期のSensorDataは生成しない。

Sensor Processは終了せず、次のセンサー取得周期へ進む。

### 3.2 センサー読み取り失敗時のdata_id

SensorDataの生成は、センサー読み取りに成功した場合だけ行う。

そのため、センサー読み取りに失敗した周期ではdata_idを消費しない。

例：

| センサー取得周期 | 結果 | data_id |
|---|---|---:|
| 1回目 | 成功 | 1 |
| 2回目 | 失敗 | 採番しない |
| 3回目 | 成功 | 2 |

### 3.3 Message Queue送信エラー

SensorDataをMessage Queueへ送信できなかった場合、エラーをログに出力する。

Queue送信はノンブロッキングで実行するため、Queue Fullの場合も待ち続けない。

処理は以下とする。

```text
SensorData生成
      ↓
Message Queue送信
      ↓
    失敗
      ↓
エラーログ出力
      ↓
現在のSensorDataを破棄
      ↓
次のセンサー取得周期
```

Queue送信失敗時に、SensorDataを再送することはしない。

### 3.4 Queue送信失敗時のdata_id

data_idはSensorData生成時に採番する。

そのため、Queue送信に失敗してデータを破棄した場合も、採番したdata_idは戻さない。

例：

```text
SensorData生成
data_id = 10
      ↓
Queue送信失敗
      ↓
SensorData破棄
      ↓
次のSensorData生成
data_id = 11
```

data_idはSensor Process内で単調に増加させる。

プロセス再起動後の採番開始値・永続化方式については、本書では新たな仕様を追加せず、データ設計で定義した方針に従う。

### 3.5 センサー取得周期

センサー取得処理は、1周期の処理完了後に5秒間隔で次の取得へ進む。

センサー読み取り失敗やQueue送信失敗が発生しても、Sensor Processは終了しない。

終了要求を受信した場合は、待機を中断して終了処理へ進む。

## 4. Message Queueのエラー処理

### 4.1 Queue初期化エラー

Sensor ProcessとCommunication Processでは、Queueの初期化方法が異なる。

| プロセス | Queueの扱い |
|---|---|
| Sensor Process | Queueを作成またはオープンする |
| Communication Process | 既存Queueだけをオープンする |

Sensor ProcessでQueueを初期化できない場合は、センサー処理を開始せずプロセスを終了する。

Communication Processでは、Sensor ProcessによるQueue作成前に起動する可能性がある。

その場合は、Queueが存在するまでオープンを再試行する。

Queueが存在しないことを示すENOENTの場合は、1秒間隔で再試行する。終了要求を受信した場合は再試行を中止する。

それ以外の初期化エラーは、原因をログに出力してプロセスを終了する。

### 4.2 Queue送信エラー

Queue送信には`mq_send()`を使用する。

Queue Fullの場合は`EAGAIN`となる。

この場合、Sensor Processは待機せず、現在のSensorDataを破棄して次の周期へ進む。

その他の送信エラーもログに出力し、現在のSensorDataを破棄する。

### 4.3 Queue受信エラー

Communication Processは`mq_receive()`でSensorDataを受信する。

受信エラーは以下のように扱う。

| エラー | 処理 |
|---|---|
| EINTR | シグナルによる割り込み。終了要求を確認して受信ループへ戻る |
| その他のエラー | エラーログを出力し、受信処理を継続する |

その他のエラーが発生した場合は、連続したエラー出力やCPUの過剰使用を避けるため、1秒待機してから受信を再試行する。

受信したデータサイズが`sizeof(SensorData)`と一致しない場合は、不正データとして破棄する。

### 4.4 Queueの終了処理

Message Queueの終了時には`mq_close()`を実行する。

`mq_close()`はプロセスが使用しているQueue descriptorを閉じる処理であり、Queue自体は削除しない。

通常のプロセス終了時に`mq_unlink()`は実行しない。

Queueの削除は通常のエラー処理や終了処理には含めない。

## 5. HTTPS通信・HTTPステータスのエラー処理

### 5.1 HTTPS通信エラー

Cloudflare Workerとの通信でlibcurlの通信エラーが発生した場合は、原則としてリトライ対象とする。

対象となるエラーの例：

- DNS名前解決失敗
- TCP接続失敗
- TLS接続失敗
- 接続タイムアウト
- レスポンスタイムアウト
- その他の通信処理中に発生したlibcurlエラー

ただし、CURLE_URL_MALFORMATはURL形式不正を示すエラーであり、設定上の問題としてリトライ対象外とする。

CloudflareClientは1回のHTTPS送信を実行し、通信結果とリトライ要否をCommunication Processへ返す。

リトライ回数や待機時間はCommunication Processが管理する。

### 5.2 HTTPタイムアウト

HTTP通信のタイムアウトは以下とする。

| 設定 | 時間 |
|---|---:|
| 接続タイムアウト | 5秒 |
| 通信全体のタイムアウト | 5秒 |

タイムアウトが発生した場合は通信失敗として扱い、リトライ対象とする。

タイムアウト時には、Worker側でデータ保存が完了している可能性がある。

そのため、リトライ時も同じSensorDataを使用し、データの値を変更しない。

### 5.3 HTTPステータス判定

HTTPステータスに応じて以下のように判定する。

| HTTPステータス | 判定 | リトライ |
|---|---|---|
| 2xx | 通信成功 | しない |
| 3xx | 通信失敗 | しない |
| 4xx | クライアント側エラー | しない |
| 5xx | サーバ側エラー | する |

HTTP 2xxの場合は送信成功として扱い、次のSensorDataを受信する。

HTTP 3xxおよび4xxはリトライ対象外とする。

HTTP 5xxは一時的なサーバ側障害の可能性があるため、リトライ対象とする。

### 5.4 HTTP 4xxの扱い

HTTP 4xxは、送信データ、認証情報、URLなどに問題がある可能性がある。

例：

- 400 Bad Request
- 401 Unauthorized
- 403 Forbidden
- 404 Not Found

同じ内容を再送しても成功する可能性が低いため、リトライしない。

エラーをログに出力し、現在のSensorDataの処理を終了する。

### 5.5 HTTP 5xxの扱い

HTTP 5xxは、Workerや接続先の一時的な障害の可能性がある。

例：

- 500 Internal Server Error
- 502 Bad Gateway
- 503 Service Unavailable
- 504 Gateway Timeout

最大3回までリトライする。

## 6. リトライ制御

### 6.1 リトライの担当

リトライ制御はCommunication Processの`main.cpp`が担当する。

CloudflareClientは1回のHTTPS送信を担当し、リトライ回数や待機時間を管理しない。

```text
Communication Process
        |
        | SensorData
        v
CloudflareClient
        |
        | 1回のHTTPS送信
        v
    通信結果
        |
        v
Communication Process
        |
        +-- 成功       → 次のSensorData
        |
        +-- リトライ対象 → 再送
        |
        +-- 対象外     → 次のSensorData
```

### 6.2 リトライ回数

1つのSensorDataに対する送信回数は、初回送信を含めて最大4回とする。

| 送信回数 | 内容 |
|---|---|
| 1回目 | 初回送信 |
| 2回目 | 1回目のリトライ |
| 3回目 | 2回目のリトライ |
| 4回目 | 3回目のリトライ |

つまり、最大リトライ回数は3回とする。

### 6.3 リトライ待ち時間

リトライ前の待ち時間は以下とする。

| 送信結果 | 次の送信までの待ち時間 |
|---|---:|
| 初回送信失敗後 | 1秒 |
| 1回目リトライ失敗後 | 2秒 |
| 2回目リトライ失敗後 | 4秒 |

```text
初回送信
   |
   | 失敗
   v
 1秒待機
   |
   v
1回目リトライ
   |
   | 失敗
   v
 2秒待機
   |
   v
2回目リトライ
   |
   | 失敗
   v
 4秒待機
   |
   v
3回目リトライ
```

### 6.4 リトライ時のSensorData

リトライ時には、最初にQueueから受信したSensorDataをそのまま使用する。

リトライのためにSensorDataを再生成してはならない。

以下の値は変更しない。

- `data_id`
- `temperature`
- `humidity`
- `timestamp`

### 6.5 リトライ成功

リトライ中にHTTP 2xxを受信した場合は、そのSensorDataの送信処理を完了する。

次のSensorDataをMessage Queueから受信する。

### 6.6 リトライ全失敗

初回送信と最大3回のリトライがすべて失敗した場合は、エラーをログに出力する。

そのSensorDataは破棄し、次のSensorDataの処理へ進む。

Communication Process自体は終了しない。

### 6.7 リトライ中の終了要求

リトライ待機中にSIGINTまたはSIGTERMを受信した場合は、待機を中断して終了処理へ進む。

新たなリトライは実行しない。

HTTP通信中に終了要求を受信した場合は、通信処理が完了するかタイムアウトするまで待機し、その後に終了処理へ進む。

終了時に処理中のSensorDataをローカルへ保存することはしない。

## 7. エラー時のデータ扱い・ログ・後続設計との対応

### 7.1 データ破棄の方針

本システムでは、Raspberry Pi側に未送信データの永続保存機能を設けない。

そのため、以下の場合はデータを破棄する。

| 発生箇所 | データの扱い |
|---|---|
| センサー読み取り失敗 | SensorDataを生成しない |
| Queue送信失敗 | 生成済みSensorDataを破棄 |
| HTTP 4xx | 送信対象のSensorDataを破棄 |
| HTTP 3xx | 送信対象のSensorDataを破棄 |
| リトライ全失敗 | 送信対象のSensorDataを破棄 |
| Communication Process終了 | Queueに残った未送信データは永続化しない |

通信失敗後に同じデータを再送する場合は、同一のSensorDataを使用する。

### 7.2 D1の重複登録防止

HTTP通信では、Worker側でD1への保存が成功した後に応答が失われる可能性がある。

この場合、Raspberry Pi側では通信失敗と判断し、同じSensorDataを再送することがある。

そのため、D1では承認済みの複合キー方式を使用する。

```sql
UNIQUE (data_id, timestamp)
```

`data_id`単独の一意制約は使用しない。

Worker側では、この複合キーによって同じSensorDataの重複登録を防止する。

### 7.3 エラーログ

エラー発生時は、原因の調査に必要な情報をログに出力する。

主な記録対象：

- エラーの種類
- 発生した処理
- `data_id`（対象データが存在する場合）
- HTTPステータス
- リトライ回数
- 通信エラー内容

例：

```text
Sensor data send failed.
data_id=10
attempt=2/4
HTTP status=503
```

共有シークレットなどの機密情報はログに出力しない。

### 7.4 エラー処理の責務

| クラス・プロセス | 責務 |
|---|---|
| Dht11Sensor | センサー読み取り結果を返す |
| Sensor Process | センサー読み取りの再試行、Queue送信エラー処理 |
| SensorDataMessageQueue | Queueの作成・オープン・送受信・クローズ |
| CloudflareClient | HTTPS送信、HTTPステータス・通信エラーの取得 |
| Communication Process | Queue受信エラー処理、通信リトライ制御 |

### 7.5 上位設計との対応

本書は以下の設計を具体化する。

- `04_data_ipc_communication.md`
  - データ受け渡し
  - HTTPS通信
  - JSONデータ

- `05_operation_recovery.md`
  - エラー処理
  - リトライ
  - タイムアウト
  - プロセス継続

- `06_system_management_security.md`
  - ログ
  - 共有シークレット

- `08_03_data_design.md`
  - SensorDataの構造
  - data_idとtimestamp
  - D1の複合キー

- `08_04_sensor.md`
  - センサー読み取り
  - Sensor Processのエラー処理

- `08_05_ipc.md`
  - Message Queueのエラー処理

- `08_06_communication.md`
  - Communication Processの通信制御

- `08_07_cloudflare_client.md`
  - HTTPS通信
  - HTTPステータス
  - 通信エラー

次の`08_09_process_flow.md`では、本書で定義したエラー処理を含め、各プロセスの起動から終了までの処理フローを整理する。