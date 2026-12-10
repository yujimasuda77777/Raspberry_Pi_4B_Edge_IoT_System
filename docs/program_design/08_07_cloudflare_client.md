# 08_07 CloudflareClient設計

## 1. 目的・対象範囲

本書では、Cloudflare WorkerとのHTTPS通信を担当する`CloudflareClient`クラスの設計を定義する。

CloudflareClientは、Communication Processから受け取った`SensorData`をJSON形式に変換し、Cloudflare WorkerへHTTPS POSTする。

本書では、以下を対象とする。

- CloudflareClientのクラス構成
- メンバー変数と関数の定義
- libcurlの初期化と終了処理
- SensorDataのJSON変換
- HTTPリクエストの生成と送信
- HTTPステータスと通信エラーの判定
- libcurl関連リソースの解放

リトライ回数と待機時間の管理はCommunication Processの責務とし、本書では扱わない。

## 2. 対象ファイルとクラス構成

### 2.1 対象ファイル

```text
include/
└── communication/
    └── CloudflareClient.h

src/
└── communication/
    └── CloudflareClient.cpp
```

### 2.2 クラスの役割

CloudflareClientは、libcurlを使用したHTTPS通信を隠蔽する。

| 処理 | 担当 |
|---|---|
| SensorDataの受け渡し | Communication Process |
| JSON生成 | CloudflareClient |
| HTTPヘッダー生成 | CloudflareClient |
| HTTPS通信 | CloudflareClient |
| HTTPステータス取得 | CloudflareClient |
| Retry要否の判定結果保持 | CloudflareClient |
| Retry回数・待機時間の管理 | Communication Process |
| Message Queueの操作 | SensorDataMessageQueue |

Communication Processは、libcurlのAPIを直接使用しない。

### 2.3 使用ライブラリ

| ライブラリ | 用途 |
|---|---|
| libcurl | HTTPS通信 |
| `<string>` | URL、Shared Secret、レスポンスの保持 |
| `<sstream>` | JSON文字列の生成 |
| `<iomanip>` | 小数点以下の桁数指定 |
| `<iostream>` | 通信関連ログの出力 |

## 3. CloudflareClientのクラス設計

### 3.1 メンバー変数

`CloudflareClient.h`に以下のメンバー変数を定義する。

| メンバー変数 | 型 | 用途 |
|---|---|---|
| `m_workerUrl` | `std::string` | Cloudflare WorkerのURL |
| `m_sharedSecret` | `std::string` | 認証用Shared Secret |
| `m_initialized` | `bool` | libcurl初期化済みかを管理 |
| `m_lastHttpStatusCode` | `long` | 最後に取得したHTTPステータスコード |
| `m_retryableError` | `bool` | 最後の送信結果がRetry対象かを管理 |

初期値は以下とする。

```cpp
m_initialized = false;
m_lastHttpStatusCode = 0;
m_retryableError = false;
```

### 3.2 コンストラクタ

```cpp
CloudflareClient(
    const std::string& workerUrl,
    const std::string& sharedSecret);
```

**処理内容**

1. Worker URLを`m_workerUrl`へ格納する。
2. Shared Secretを`m_sharedSecret`へ格納する。
3. `m_initialized`を`false`にする。
4. HTTPステータスコードを`0`にする。
5. Retry判定結果を`false`にする。

コンストラクタではlibcurlの初期化を行わない。

### 3.3 デストラクタ

```cpp
~CloudflareClient();
```

**処理内容**

1. `m_initialized`が`true`の場合、`curl_global_cleanup()`を呼び出す。
2. `m_initialized`を`false`にする。

HTTPリクエスト単位で生成するCURLオブジェクトとHTTPヘッダーリストは、`sendSensorData()`内で解放する。

### 3.4 initialize()

```cpp
bool initialize();
```

**戻り値**

| 戻り値 | 意味 |
|---|---|
| `true` | 初期化成功 |
| `false` | 初期化失敗 |

**処理内容**

1. Worker URLが空でないことを確認する。
2. Shared Secretが空でないことを確認する。
3. Worker URLがHTTPS形式であることを確認する。
4. `curl_global_init(CURL_GLOBAL_DEFAULT)`を実行する。
5. libcurlの初期化結果を確認する。
6. 成功した場合、`m_initialized`を`true`にする。

初期化に失敗した場合は`false`を返す。

すでに初期化済みの場合は、重複して`curl_global_init()`を実行せず、成功として扱う。

HTTPS URL以外は初期化対象としない。

### 3.5 sendSensorData()

```cpp
bool sendSensorData(const SensorData& data);
```

**引数**

| 引数 | 型 | 意味 |
|---|---|---|
| `data` | `const SensorData&` | 送信対象のセンサーデータ |

**戻り値**

| 戻り値 | 意味 |
|---|---|
| `true` | HTTP送信成功 |
| `false` | HTTP送信失敗 |

1回のHTTP送信を担当する。Retryは実施しない。

### 3.6 getLastHttpStatusCode()

```cpp
long getLastHttpStatusCode() const;
```

最後に取得したHTTPステータスコードを返す。

HTTPステータスを取得できなかった場合は`0`とする。

### 3.7 isRetryableError()

```cpp
bool isRetryableError() const;
```

最後の送信結果がRetry対象かどうかを返す。

Retry回数や待機時間は管理しない。

## 4. 初期化・終了処理

### 4.1 初期化の順序

Communication Processから`initialize()`を呼び出す。

```text
CloudflareClient生成
        ↓
Worker URL確認
        ↓
Shared Secret確認
        ↓
HTTPS URL確認
        ↓
curl_global_init()
        ↓
初期化結果確認
        ↓
m_initialized = true
```

URL、Shared Secret、libcurlのいずれかの初期化に失敗した場合は、初期化失敗とする。

Communication Processは初期化失敗時に起動処理を中止する。

### 4.2 libcurlの初期化と終了

libcurlのグローバル初期化は`initialize()`で行い、グローバル終了処理はデストラクタで行う。

```text
initialize()
    ↓
curl_global_init()
    ↓
HTTP送信処理
    ↓
sendSensorData()終了
    ↓
CloudflareClient破棄
    ↓
curl_global_cleanup()
```

本システムではCloudflareClientをCommunication Process内で1インスタンス使用する。

`curl_global_cleanup()`は、そのインスタンスが使用するHTTPリクエスト処理をすべて終了した後に実行する。

### 4.3 HTTPリクエスト単位のリソース

`sendSensorData()`では、HTTPリクエストごとに以下を生成する。

| リソース | 生成API | 解放API |
|---|---|---|
| CURLオブジェクト | `curl_easy_init()` | `curl_easy_cleanup()` |
| HTTPヘッダーリスト | `curl_slist_append()` | `curl_slist_free_all()` |

生成に失敗した場合や途中でエラーが発生した場合も、生成済みのリソースを解放してから関数を終了する。

## 5. SensorDataのJSON変換

### 5.1 JSONの項目

SensorDataの各メンバーを、同名のJSON項目へ変換する。

| SensorData | JSON |
|---|---|
| `data_id` | `data_id` |
| `temperature` | `temperature` |
| `humidity` | `humidity` |
| `timestamp` | `timestamp` |

### 5.2 JSON形式

送信するJSONは以下の形式とする。

```json
{
  "data_id": 10,
  "temperature": 25.4,
  "humidity": 60.0,
  "timestamp": 1750000000
}
```

### 5.3 数値の出力形式

温度と湿度は、小数点以下1桁で出力する。

実装では以下を使用する。

```cpp
std::fixed
std::setprecision(1)
```

`data_id`と`timestamp`は整数として出力する。

### 5.4 データの変更禁止

CloudflareClientでは、SensorDataの値や意味を変更しない。

- `data_id`を新規生成しない。
- `timestamp`を通信時刻に変更しない。
- 温度・湿度の値を再計算しない。
- Retryのためにデータを書き換えない。

JSON生成は`std::ostringstream`を使用する。

## 6. HTTPS送信処理

### 6.1 通信先とHTTPヘッダー

通信先URLはコンストラクタで受け取った`m_workerUrl`を使用する。

HTTPメソッドはPOSTとする。

設定するHTTPヘッダーは以下の2つとする。

```text
Content-Type: application/json
X-Edge-IoT-Shared-Secret: <secret>
```

Shared Secretは`m_sharedSecret`から取得する。

Shared Secretをログへ出力してはならない。

### 6.2 HTTPS通信設定

libcurlに以下を設定する。

| 設定 | libcurlオプション | 値 |
|---|---|---|
| 通信先URL | `CURLOPT_URL` | `m_workerUrl` |
| HTTPメソッド | `CURLOPT_POST` | `1L` |
| POST本文 | `CURLOPT_POSTFIELDS` | JSON文字列 |
| HTTPヘッダー | `CURLOPT_HTTPHEADER` | 生成したヘッダーリスト |
| レスポンス受信関数 | `CURLOPT_WRITEFUNCTION` | `writeCallback` |
| レスポンス格納先 | `CURLOPT_WRITEDATA` | レスポンス文字列 |
| 通信全体のタイムアウト | `CURLOPT_TIMEOUT` | `5L` |
| 接続タイムアウト | `CURLOPT_CONNECTTIMEOUT` | `5L` |
| TLS証明書検証 | `CURLOPT_SSL_VERIFYPEER` | `1L` |
| TLSホスト名検証 | `CURLOPT_SSL_VERIFYHOST` | `2L` |

HTTPS通信ではTLS証明書と接続先ホスト名の検証を有効にする。

タイムアウトは通信全体で5秒とする。接続タイムアウトも5秒に設定するが、通信全体のタイムアウトを超えて処理するものではない。

### 6.3 レスポンス受信

HTTPレスポンス本文は`writeCallback()`で受信する。

受信したデータは、`std::string`へ追加する。

レスポンス本文は通信結果の調査に利用できるよう受信するが、成功・失敗の判定には使用しない。

### 6.4 HTTP送信処理の順序

`sendSensorData()`の処理順序を以下とする。

1. HTTPステータスコードを`0`に戻す。
2. Retry判定結果を`false`に戻す。
3. 初期化済みか確認する。
4. SensorDataからJSON文字列を生成する。
5. `curl_easy_init()`でCURLオブジェクトを生成する。
6. HTTPレスポンス格納用の文字列を用意する。
7. HTTPヘッダーリストを生成する。
8. libcurlの各通信設定を行う。
9. `curl_easy_perform()`でHTTP POSTを実行する。
10. 通信結果を判定する。
11. HTTPヘッダーリストを解放する。
12. CURLオブジェクトを解放する。
13. 送信結果を返す。

途中でエラーが発生した場合も、生成済みリソースを解放してから終了する。

### 6.5 libcurl APIの戻り値確認

libcurlの設定APIは戻り値を確認する。

対象APIは以下とする。

- `curl_easy_setopt()`
- `curl_slist_append()`
- `curl_easy_perform()`
- `curl_easy_getinfo()`

`curl_easy_setopt()`が失敗した場合はHTTP送信を実行せず、エラーとして終了する。

`curl_slist_append()`が失敗した場合はヘッダー生成を中止し、生成済みヘッダーリストを解放する。

`curl_easy_getinfo()`が失敗した場合はHTTPステータスを取得できなかったものとして扱う。

これらのローカル設定・API操作の失敗は、HTTPサーバ側の一時的な障害とは区別し、Retry対象外とする。

## 7. 通信結果・エラー処理

### 7.1 HTTPステータスの取得

`curl_easy_perform()`が成功した場合は、`curl_easy_getinfo()`でHTTPステータスコードを取得する。

取得した値を`m_lastHttpStatusCode`へ格納する。

### 7.2 通信成功の判定

HTTPステータスコードが200以上300未満の場合を成功とする。

```text
HTTP 2xx
    ↓
送信成功
    ↓
sendSensorData() = true
```

HTTPステータスが2xx以外の場合は送信失敗とする。

### 7.3 Retry対象の判定

Retry対象の判定結果は`m_retryableError`へ格納する。

| 発生内容 | sendSensorData() | Retry対象 |
|---|---|---|
| HTTP 2xx | `true` | `false` |
| HTTP 5xx | `false` | `true` |
| HTTP 4xx | `false` | `false` |
| その他のHTTPステータス | `false` | `false` |
| libcurl通信エラー | `false` | `true` |
| CURLオブジェクト生成失敗 | `false` | `true` |
| 初期化未完了 | `false` | `true` |
| libcurl設定APIの失敗 | `false` | `false` |
| HTTPヘッダー生成失敗 | `false` | `false` |
| HTTPステータス取得失敗 | `false` | `false` |
| URL形式不正（CURLE_URL_MALFORMAT）| `false` | `false` |

URL形式不正は通信先の設定に起因するエラーであり、一時的な通信障害ではないためRetry対象外とする。
libcurl通信エラーには、DNS解決失敗、TCP接続失敗、TLS接続失敗、タイムアウトなどが含まれる。

### 7.4 Communication Processへの結果返却

Communication Processは、以下の関数を使用して通信結果を取得する。

```cpp
client.sendSensorData(data);
client.getLastHttpStatusCode();
client.isRetryableError();
```

送信失敗時に`isRetryableError()`が`true`であれば、Communication Process側でRetryを判断する。

`false`の場合は再送しない。

Retry回数と待機時間は08_08_error_retry.mdで定義する。

### 7.5 リソース解放

HTTP送信処理の終了時には、以下の順序でリソースを解放する。

1. `curl_slist_free_all()`でHTTPヘッダーリストを解放する。
2. `curl_easy_cleanup()`でCURLオブジェクトを解放する。

CloudflareClientのデストラクタでは、初期化済みの場合に`curl_global_cleanup()`を実行する。

### 7.6 ログ出力

通信障害の調査に必要な情報をログへ出力する。

対象は以下とする。

- 送信対象の`data_id`
- HTTPステータスコード
- libcurlの通信エラー内容
- 初期化失敗
- HTTP設定・ヘッダー生成の失敗

Shared Secretはログへ出力しない。

---

以上の設計により、CloudflareClientはSensorDataのJSON変換とHTTPS送信を担当し、Communication Processは送信結果に基づくRetry制御を担当する。