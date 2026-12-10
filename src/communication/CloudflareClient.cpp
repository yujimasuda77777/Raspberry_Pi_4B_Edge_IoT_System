#include "communication/CloudflareClient.h"  // CloudflareClientクラスの宣言とメンバ変数を使用する

#include <curl/curl.h>  // HTTP通信、リクエスト設定、レスポンス受信を行うlibcurlを使用する

#include <iomanip>   // JSON出力時の小数点以下の桁数を指定する
#include <iostream>  // 標準出力・標準エラー出力へログを出力する
#include <limits>    // size_tの最大値を取得する
#include <sstream>   // 数値と文字列を連結してJSON文字列を組み立てる
#include <string>    // URL、認証情報、JSON、レスポンスを文字列として扱う

// Shared Secretを設定するHTTP Header名
const std::string SHARED_SECRET_HEADER_NAME =
    "X-Edge-IoT-Shared-Secret";

/**
 * @brief HTTPレスポンス受信Callback
 */
static size_t writeCallback(
    char* contents,
    size_t size,
    size_t nmemb,
    void* userData)
{
    // sizeとnmembの乗算でオーバーフローしないことを確認する
    if (nmemb != 0 &&
        size > std::numeric_limits<size_t>::max() / nmemb)
    {
        return 0;
    }

    // 今回受信したデータの総バイト数を計算する
    const size_t totalSize =
        size * nmemb;

    // 呼び出し側から渡されたレスポンス格納先を取得する
    std::string* response =
        static_cast<std::string*>(userData);

    // レスポンス格納先が無効な場合は受信失敗を返す
    if (response == nullptr)
    {
        return 0;
    }

    // 受信データをレスポンス文字列の末尾に追加する
    // メモリ確保などで例外が発生してもC言語のCallback境界を越えないようにする
    try
    {
        response->append(
            contents,
            totalSize);
    }
    catch (...)
    {
        // 受信データを格納できなかったことをlibcurlへ通知する
        return 0;
    }

    // 処理したバイト数をlibcurlへ返す
    return totalSize;
}

/**
 * @brief コンストラクタ
 */
CloudflareClient::CloudflareClient(
    const std::string& workerUrl,
    const std::string& sharedSecret)
    // 通信先URL、認証情報、通信状態を初期化する
    : m_workerUrl(workerUrl),
      m_sharedSecret(sharedSecret),
      m_initialized(false),
      m_lastHttpStatusCode(0),
      m_retryableError(false)
{
}

/**
 * @brief デストラクタ
 */
CloudflareClient::~CloudflareClient()
{
    // libcurlを初期化済みの場合だけグローバル終了処理を行う
    if (m_initialized)
    {
        curl_global_cleanup();

        // libcurlの終了処理が完了したことを記録する
        m_initialized = false;
    }
}

/**
 * @brief HTTP通信機能を初期化する
 */
bool CloudflareClient::initialize()
{
    // すでに初期化済みの場合は重複して初期化しない
    if (m_initialized)
    {
        return true;
    }

    // 送信先URLが空の場合は初期化を中止する
    if (m_workerUrl.empty())
    {
        std::cerr
            << "Cloudflare Worker URL is empty."
            << std::endl;

        return false;
    }

    // Shared Secretが空の場合は初期化を中止する
    if (m_sharedSecret.empty())
    {
        std::cerr
            << "Cloudflare Shared Secret is empty."
            << std::endl;

        return false;
    }

    // Worker URLがHTTPS形式であることを確認する
    if (m_workerUrl.compare(0, 8, "https://") != 0)
    {
        std::cerr
            << "Cloudflare Worker URL must use HTTPS."
            << std::endl;

        return false;
    }

    // libcurl全体を初期化する
    const CURLcode result =
        curl_global_init(
            CURL_GLOBAL_DEFAULT);

    // 初期化に失敗した場合はエラー内容を出力する
    if (result != CURLE_OK)
    {
        std::cerr
            << "libcurl initialize failed: "
            << curl_easy_strerror(result)
            << std::endl;

        return false;
    }

    // libcurlの初期化成功を記録する
    m_initialized = true;

    std::cout
        << "Cloudflare client initialized."
        << std::endl;

    return true;
}

/**
 * @brief SensorDataをCloudflare Workerへ送信する
 */
bool CloudflareClient::sendSensorData(
    const SensorData& data)
{
    // 前回のHTTPステータスとRetry判定結果をリセットする
    m_lastHttpStatusCode = 0;
    m_retryableError = false;

    // libcurlが初期化されていない場合は送信しない
    if (!m_initialized)
    {
        std::cerr
            << "Cloudflare client is not initialized."
            << std::endl;

        // 初期化されていない状態をRetry対象として記録する
        m_retryableError = true;

        return false;
    }

    // JSON文字列を組み立てるストリームを生成する
    std::ostringstream jsonStream;

    // SensorDataの各メンバをJSON形式の文字列に出力する
    // 温度と湿度は小数点以下1桁で出力する
    jsonStream
        << std::fixed
        << std::setprecision(1)
        << "{"
        << "\"data_id\":"
        << data.data_id
        << ","
        << "\"temperature\":"
        << data.temperature
        << ","
        << "\"humidity\":"
        << data.humidity
        << ","
        << "\"timestamp\":"
        << data.timestamp
        << "}";

    // 組み立てたJSONを文字列として取得する
    const std::string jsonData =
        jsonStream.str();

    // 送信対象のデータIDをログに出力する
    std::cout
        << "HTTP POST. "
        << "data_id="
        << data.data_id
        << std::endl;

    // HTTPリクエストに使用するCURLオブジェクトを生成する
    CURL* curl =
        curl_easy_init();

    // CURLオブジェクトの生成に失敗した場合は送信を中止する
    if (curl == nullptr)
    {
        std::cerr
            << "curl_easy_init failed. "
            << "data_id="
            << data.data_id
            << std::endl;

        // CURLオブジェクト生成失敗はRetry対象とする
        m_retryableError = true;

        return false;
    }

    // HTTPレスポンス本文の格納先を用意する
    std::string response;

    // HTTP Headerリストを初期化する
    struct curl_slist* headers = nullptr;

    // リクエスト本文がJSON形式であることをHeaderに設定する
    headers = curl_slist_append(
        headers,
        "Content-Type: application/json");

    // Header追加に失敗した場合は送信を中止する
    if (headers == nullptr)
    {
        std::cerr
            << "HTTP Content-Type header creation failed. "
            << "data_id="
            << data.data_id
            << std::endl;

        // CURLオブジェクトを解放する
        curl_easy_cleanup(curl);

        // Header生成失敗はRetry対象外とする
        m_retryableError = false;

        return false;
    }

    // Shared Secretを認証用Headerの文字列に連結する
    const std::string authenticationHeader =
        SHARED_SECRET_HEADER_NAME
        + ": "
        + m_sharedSecret;

    // 認証用Headerをリストに追加する
    struct curl_slist* appendedHeaders =
        curl_slist_append(
            headers,
            authenticationHeader.c_str());

    // Header追加に失敗した場合は生成済みリストを解放する
    if (appendedHeaders == nullptr)
    {
        std::cerr
            << "Authentication header creation failed. "
            << "data_id="
            << data.data_id
            << std::endl;

        // すでに生成されているHeaderリストを解放する
        curl_slist_free_all(headers);

        // CURLオブジェクトを解放する
        curl_easy_cleanup(curl);

        // Header生成失敗はRetry対象外とする
        m_retryableError = false;

        return false;
    }

    // 追加に成功したHeaderリストを更新する
    headers = appendedHeaders;

    // libcurlの設定APIを呼び出す処理をまとめる
    const auto setOption =
        [curl](CURLoption option, auto value) -> CURLcode
        {
            return curl_easy_setopt(
                curl,
                option,
                value);
        };

    // libcurlの設定結果を確認し、失敗した場合はログを出力する
    const auto configureOption =
        [&setOption, &data](
            CURLoption option,
            auto value,
            const char* optionName) -> bool
        {
            // 指定されたlibcurlオプションを設定する
            const CURLcode result =
                setOption(
                    option,
                    value);

            // 設定に失敗した場合はエラー内容を出力する
            if (result != CURLE_OK)
            {
                std::cerr
                    << "libcurl option setting failed. "
                    << "option="
                    << optionName
                    << ", data_id="
                    << data.data_id
                    << ", error="
                    << curl_easy_strerror(result)
                    << std::endl;

                return false;
            }

            return true;
        };

    // HTTPリクエストの設定を順番に行う
    // いずれかの設定に失敗した場合はHTTP送信を実行しない
    const bool configurationSuccess =
        configureOption(
            CURLOPT_URL,
            m_workerUrl.c_str(),
            "CURLOPT_URL")
        &&
        configureOption(
            CURLOPT_POST,
            1L,
            "CURLOPT_POST")
        &&
        configureOption(
            CURLOPT_POSTFIELDS,
            jsonData.c_str(),
            "CURLOPT_POSTFIELDS")
        &&
        configureOption(
            CURLOPT_HTTPHEADER,
            headers,
            "CURLOPT_HTTPHEADER")
        &&
        configureOption(
            CURLOPT_WRITEFUNCTION,
            writeCallback,
            "CURLOPT_WRITEFUNCTION")
        &&
        configureOption(
            CURLOPT_WRITEDATA,
            &response,
            "CURLOPT_WRITEDATA")
        &&
        configureOption(
            CURLOPT_TIMEOUT,
            5L,
            "CURLOPT_TIMEOUT")
        &&
        configureOption(
            CURLOPT_CONNECTTIMEOUT,
            5L,
            "CURLOPT_CONNECTTIMEOUT")
        &&
        configureOption(
            CURLOPT_SSL_VERIFYPEER,
            1L,
            "CURLOPT_SSL_VERIFYPEER")
        &&
        configureOption(
            CURLOPT_SSL_VERIFYHOST,
            2L,
            "CURLOPT_SSL_VERIFYHOST");

    // libcurlの設定に失敗した場合は送信せずにリソースを解放する
    if (!configurationSuccess)
    {
        // HTTP Headerリストを解放する
        curl_slist_free_all(headers);

        // CURLオブジェクトを解放する
        curl_easy_cleanup(curl);

        // ローカル設定APIの失敗はRetry対象外とする
        m_retryableError = false;

        return false;
    }

    // HTTPリクエストを実行する
    const CURLcode result =
        curl_easy_perform(curl);

    // 送信結果を失敗として初期化する
    bool success = false;

    // libcurlの通信処理が失敗した場合はエラーを出力する
    // libcurlの通信処理が失敗した場合はエラーを出力する
    if (result != CURLE_OK)
    {
        std::cerr
            << "HTTP communication failed. "
            << "data_id="
            << data.data_id
            << ", error="
            << curl_easy_strerror(result)
            << std::endl;

        // URL形式不正は設定上の問題であり、Retry対象外とする
        if (result == CURLE_URL_MALFORMAT)
        {
            m_retryableError = false;
        }
        // その他のlibcurl通信エラーはRetry対象とする
        else
        {
            m_retryableError = true;
        }
    }
    else
    {
        // HTTPレスポンスのステータスコードを取得する
        const CURLcode infoResult =
            curl_easy_getinfo(
                curl,
                CURLINFO_RESPONSE_CODE,
                &m_lastHttpStatusCode);

        // HTTPステータスの取得に失敗した場合はエラーを出力する
        if (infoResult != CURLE_OK)
        {
            std::cerr
                << "HTTP status retrieval failed. "
                << "data_id="
                << data.data_id
                << ", error="
                << curl_easy_strerror(infoResult)
                << std::endl;

            // HTTPステータスを取得できなかった場合は0とする
            m_lastHttpStatusCode = 0;

            // HTTPステータス取得APIの失敗はRetry対象外とする
            m_retryableError = false;
        }
        else
        {
            std::cout
                << "HTTP status="
                << m_lastHttpStatusCode
                << std::endl;

            // HTTPステータスコードが2xxの場合は送信成功とする
            if (m_lastHttpStatusCode >= 200 &&
                m_lastHttpStatusCode < 300)
            {
                success = true;
                m_retryableError = false;
            }
            // HTTPステータスコードが5xxの場合はRetry対象とする
            else if (
                m_lastHttpStatusCode >= 500 &&
                m_lastHttpStatusCode < 600)
            {
                std::cerr
                    << "HTTP 5xx received. "
                    << "data_id="
                    << data.data_id
                    << std::endl;

                m_retryableError = true;
            }
            // 2xx・5xx以外の場合はRetry対象外とする
            else
            {
                std::cerr
                    << "HTTP 3xx, 4xx or other error received. "
                    << "data_id="
                    << data.data_id
                    << std::endl;

                m_retryableError = false;
            }
        }
    }

    // HTTP Headerリストを解放する
    curl_slist_free_all(headers);

    // CURLオブジェクトを解放する
    curl_easy_cleanup(curl);

    // HTTP送信処理の成否を返す
    return success;
}

/**
 * @brief 最後のHTTPステータスコードを取得する
 */
long CloudflareClient::getLastHttpStatusCode() const
{
    // 保存されているHTTPステータスコードを返す
    return m_lastHttpStatusCode;
}

/**
 * @brief 最後の通信がRetry対象か取得する
 */
bool CloudflareClient::isRetryableError() const
{
    // 保存されているRetry判定結果を返す
    return m_retryableError;
}