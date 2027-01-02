/* Modern TLS transport for the developer-only RetroAchievements preview.
 * No URL negotiation, redirects, system/SD CA fallback or award traffic. */
#include <curl/curl.h>
#ifdef CTR_RA_TLS_PINNED
#if LIBCURL_VERSION_NUM != 0x081800
#error "Pinned curl 8.24.0 required"
#endif
#endif
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "3ds_ra_http.h"
#ifdef __3DS__
#include <3ds.h>
#include <malloc.h>
#include "3ds_platform.h"
extern void *__real_malloc(size_t);
extern void *__real_memalign(size_t,size_t);
#define RA_ALLOC __real_malloc
#else
#define RA_ALLOC malloc
#endif

#define RA_CA_MAX (256u * 1024u)
#define RA_DER_MAX 16384u
typedef struct {
    char *data;
    size_t used, capacity;
    const bool *cancel;
    bool fatal;
} Response;

static size_t Receive(char *bytes, size_t size, size_t count, void *userdata)
{
    Response *r=userdata;
    if (CtrRaAsync_Cancelled(r->cancel)) return 0;
    if (size && count > SIZE_MAX/size) {r->fatal=true;return 0;}
    size_t n=size*count;
    if(n>CTR_RA_RESPONSE_MAX-r->used){r->fatal=true;return 0;}
    if(r->capacity<r->used+n+1){
        size_t cap=r->capacity?r->capacity*2:16385u;
        if(cap<r->used+n+1)cap=r->used+n+1;
        if(cap>CTR_RA_RESPONSE_MAX+1u)cap=CTR_RA_RESPONSE_MAX+1u;
        char *grown=RA_ALLOC(cap);
        if(!grown){r->fatal=true;return 0;}
        if(r->data){
            memcpy(grown,r->data,r->used);
            CtrRa_Wipe(r->data,r->capacity);
            free(r->data);
        }
        r->data=grown;r->capacity=cap;
    }
    memcpy(r->data+r->used,bytes,n);r->used+=n;r->data[r->used]=0;
    return n;
}
static int Progress(void *userdata,curl_off_t downTotal,curl_off_t downNow,
                    curl_off_t upTotal,curl_off_t upNow)
{
    Response *r=userdata;(void)downNow;(void)upTotal;(void)upNow;
    if(downTotal>CTR_RA_RESPONSE_MAX){r->fatal=true;return 1;}
    return CtrRaAsync_Cancelled(r->cancel)?1:0;
}
static int BeforeRequest(void *userdata,char *primary,char *local,int port,int localPort)
{
    Response *r=userdata;(void)primary;(void)local;(void)port;(void)localPort;
    return CtrRaAsync_Cancelled(r->cancel)?CURL_PREREQFUNC_ABORT:CURL_PREREQFUNC_OK;
}

/* The existing SHA-verified build input is DER; a verified PEM bundle
 * may also be supplied. Convert DER to in-memory PEM, never a temporary
 * file or an SD-wide CA bundle. */
static char *ToPem(const CtrRaTls *tls,size_t *length)
{
    static const char begin[]="-----BEGIN CERTIFICATE-----\n";
    static const char end[]="-----END CERTIFICATE-----\n";
    static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if(!tls||!tls->rootDer||!tls->rootSize||tls->rootSize>RA_CA_MAX)return NULL;
    size_t n=tls->rootSize;
    if(n>=sizeof(begin)-1 && !memcmp(tls->rootDer,begin,sizeof(begin)-2)){
        if(memchr(tls->rootDer,0,n))return NULL;
        char *out=RA_ALLOC(n+1);
        if(out){memcpy(out,tls->rootDer,n);out[n]=0;*length=n;}
        return out;
    }
    if(n<128||n>RA_DER_MAX||tls->rootDer[0]!=0x30)return NULL;
    size_t encoded=4*((n+2)/3);
    size_t cap=sizeof(begin)+encoded+encoded/64+sizeof(end)+2;
    char *out=RA_ALLOC(cap);if(!out)return NULL;
    size_t used=0,col=0;
    memcpy(out,begin,sizeof(begin)-1);used=sizeof(begin)-1;
    for(size_t i=0;i<n;i+=3){
        uint32_t value=(uint32_t)tls->rootDer[i]<<16;
        if(i+1<n)value|=(uint32_t)tls->rootDer[i+1]<<8;
        if(i+2<n)value|=tls->rootDer[i+2];
        out[used++]=alphabet[(value>>18)&63u];
        out[used++]=alphabet[(value>>12)&63u];
        out[used++]=i+1<n?alphabet[(value>>6)&63u]:'=';
        out[used++]=i+2<n?alphabet[value&63u]:'=';
        col+=4;
        if(col==64){out[used++]='\n';col=0;}
    }
    if(col)out[used++]='\n';
    memcpy(out+used,end,sizeof(end));used+=sizeof(end)-1;
    *length=used;return out;
}

static int Perform(const char *url,const char *post,char **body,size_t *size,
                   const bool *cancel,const CtrRaTls *tls,bool head)
{
    if(!body||!size)return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    *body=NULL;*size=0;
    if(!cancel||CtrRaAsync_Cancelled(cancel)||(!head&&!CtrRaProtocol_PostAllowed(post)))
        return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    size_t pemSize=0;
    char *pem=ToPem(tls,&pemSize);
    if(!pem)return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    int code=RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    CURL *curl=NULL;
    struct curl_slist *headers=NULL;
    bool curlReady=false;
    Response r={.cancel=cancel};
#ifdef __3DS__
    /* One request at a time in the existing network worker. No cache
     * eviction from vendor-library allocations on this worker. */
    CtrPlatform_SuppressHeapYield(true);
    u32 *soc=__real_memalign(0x1000,0x100000);
    bool socReady=false;
    if(!soc)goto done;
    if(R_FAILED(socInit(soc,0x100000)))goto done;
    socReady=true;
#endif
    if(curl_global_init(CURL_GLOBAL_DEFAULT)!=CURLE_OK)goto done;
    curlReady=true;
    curl=curl_easy_init();if(!curl)goto done;
    struct curl_blob ca={pem,pemSize,CURL_BLOB_NOCOPY};
    struct curl_slist *h=curl_slist_append(headers,"Content-Type: application/x-www-form-urlencoded");
    if(!h)goto done;
    headers=h;h=curl_slist_append(headers,"Accept-Encoding: identity");
    if(!h)goto done;
    headers=h;
#define SET(option,value) do { if(curl_easy_setopt(curl,option,value)!=CURLE_OK)goto done; }while(0)
    SET(CURLOPT_URL,url);
    SET(CURLOPT_PROTOCOLS_STR,"https");
    SET(CURLOPT_REDIR_PROTOCOLS_STR,"https");
    SET(CURLOPT_FOLLOWLOCATION,0L);
    SET(CURLOPT_MAXREDIRS,0L);
#ifdef CTR_RA_TLS_PINNED
    /* The pinned static build removes proxy and netrc support entirely.
     * Explicitly disable them too if the library accepts these options. */
    CURLcode proxyOption=curl_easy_setopt(curl,CURLOPT_PROXY,"");
    CURLcode netrcOption=curl_easy_setopt(curl,CURLOPT_NETRC,(long)CURL_NETRC_IGNORED);
    if((proxyOption!=CURLE_OK&&proxyOption!=CURLE_UNKNOWN_OPTION&&proxyOption!=CURLE_NOT_BUILT_IN)||
       (netrcOption!=CURLE_OK&&netrcOption!=CURLE_UNKNOWN_OPTION&&netrcOption!=CURLE_NOT_BUILT_IN))goto done;
#else
    SET(CURLOPT_PROXY,"");
    SET(CURLOPT_NETRC,(long)CURL_NETRC_IGNORED);
#endif
    SET(CURLOPT_SSL_VERIFYPEER,1L);
    SET(CURLOPT_SSL_VERIFYHOST,2L);
    SET(CURLOPT_SSLVERSION,(long)CURL_SSLVERSION_TLSv1_2);
    SET(CURLOPT_CAINFO,NULL);
    SET(CURLOPT_CAPATH,NULL);
    SET(CURLOPT_CAINFO_BLOB,&ca);
    SET(CURLOPT_NOSIGNAL,1L);
    SET(CURLOPT_HTTP_VERSION,(long)CURL_HTTP_VERSION_1_1);
    SET(CURLOPT_CONNECTTIMEOUT_MS,5000L);
    SET(CURLOPT_TIMEOUT_MS,30000L);
    SET(CURLOPT_LOW_SPEED_LIMIT,1L);
    SET(CURLOPT_LOW_SPEED_TIME,5L);
    SET(CURLOPT_MAXFILESIZE_LARGE,(curl_off_t)CTR_RA_RESPONSE_MAX);
    SET(CURLOPT_HTTP_CONTENT_DECODING,0L);
    SET(CURLOPT_USERAGENT,CTR_RA_USER_AGENT);
    SET(CURLOPT_HTTPHEADER,headers);
    if(head){SET(CURLOPT_NOBODY,1L);}
    else{
        SET(CURLOPT_POST,1L);
        SET(CURLOPT_POSTFIELDS,post);
        SET(CURLOPT_POSTFIELDSIZE_LARGE,(curl_off_t)strlen(post));
    }
    SET(CURLOPT_WRITEFUNCTION,Receive);
    SET(CURLOPT_WRITEDATA,&r);
    SET(CURLOPT_NOPROGRESS,0L);
    SET(CURLOPT_XFERINFOFUNCTION,Progress);
    SET(CURLOPT_XFERINFODATA,&r);
    SET(CURLOPT_PREREQFUNCTION,BeforeRequest);
    SET(CURLOPT_PREREQDATA,&r);
#undef SET
    if(CtrRaAsync_Cancelled(cancel))goto done;
    CURLcode result=curl_easy_perform(curl);
    if(result!=CURLE_OK){
        if(!r.fatal&&!CtrRaAsync_Cancelled(cancel)){
            switch(result){
            case CURLE_COULDNT_RESOLVE_HOST:case CURLE_COULDNT_CONNECT:
            case CURLE_OPERATION_TIMEDOUT:case CURLE_PARTIAL_FILE:
            case CURLE_SEND_ERROR:case CURLE_RECV_ERROR:case CURLE_GOT_NOTHING:
                code=RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;break;
            default: break; /* TLS, protocol, resource errors fail closed */
            }
        }
        goto done;
    }
    if(CtrRaAsync_Cancelled(cancel)||r.fatal)goto done;
    long status=0;curl_off_t expected=-1;
    if(curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status)!=CURLE_OK
        ||curl_easy_getinfo(curl,CURLINFO_CONTENT_LENGTH_DOWNLOAD_T,&expected)!=CURLE_OK
        ||status<200||status>599||(!head&&status>=300&&status<400))goto done;
    if(!head&&expected>=0&&(uint64_t)expected!=r.used){code=RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;goto done;}
    if(!r.data){r.data=RA_ALLOC(1);if(!r.data)goto done;r.data[0]=0;r.capacity=1;}
    if(CtrRaAsync_Cancelled(cancel))goto done;
    *body=r.data;*size=r.used;r.data=NULL;code=(int)status;
done:
    if(curl)curl_easy_cleanup(curl);
    if(headers)curl_slist_free_all(headers);
    if(curlReady)curl_global_cleanup();
    if(r.data){CtrRa_Wipe(r.data,r.capacity);free(r.data);}
    free(pem);
#ifdef __3DS__
    if(socReady)socExit();
    free(soc);
    CtrPlatform_SuppressHeapYield(false);
#endif
    /* Final check after backend cleanup: never deliver a response cancelled
     * while closing the connection, including a successful login token. */
    if(*body&&CtrRaAsync_Cancelled(cancel)){
        CtrRa_Wipe(*body,*size);free(*body);*body=NULL;*size=0;
        code=RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    }
    return code;
}
int CtrRaHttp_Post(const char *post,char **body,size_t *size,
                   const bool *cancel,void *userdata)
{
    return Perform(CTR_RA_URL,post,body,size,cancel,userdata,false);
}
#ifdef CTR_RA_HTTP_LOCAL_TEST
/* Local TLS fixtures only. This symbol never exists in the native build. */
int CtrRaHttp_TestLocal(const char *url,const char *post,char **body,size_t *size,
                        const bool *cancel,const CtrRaTls *tls)
{
    if(!url||strncmp(url,"https://localhost:",18))return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    return Perform(url,post,body,size,cancel,tls,false);
}
#endif

#if defined(CTR_RA_TLS_DIAGNOSTIC) && defined(__3DS__)
/* A separately built, explicit opt-in standalone tester can exercise the
 * exact TLS backend without any account or achievement request. */
int CtrRaHttp_ProbePublic(const CtrRaTls *tls,const bool *cancel)
{
    char *body=NULL;size_t size=0;
    int code=Perform("https://retroachievements.org/",NULL,&body,&size,cancel,tls,true);
    if(body){CtrRa_Wipe(body,size);free(body);}
    return code;
}
#endif
