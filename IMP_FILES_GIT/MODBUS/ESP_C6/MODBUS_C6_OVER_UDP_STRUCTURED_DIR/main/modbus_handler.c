#include "modbus_handler.h"
#include "modbus_crc.h"
#include "register_config.h"
#include <errno.h>
#include <stdint.h>
#include "esp_log.h"
#include "lwip/sockets.h"
#define MODBUS_UNIT_ID 1
#define REGISTER_COUNT 2
#define MAX_MODBUS_ADU 256
static const char *TAG="MODBUS_HANDLER";
static int send_exception(int sock,const uint8_t *req,const struct sockaddr_in *client,socklen_t alen,uint8_t fc,uint8_t ex) \
{
    uint8_t r[11]={req[0],req[1],0,0,0,5,req[6],(uint8_t)(fc|0x80),ex,0,0};
    modbus_append_crc(r,9);
    int n=sendto(sock,r,sizeof(r),0,(const struct sockaddr *)client,alen);
    if(n!=(int)sizeof(r))ESP_LOGE(TAG,"Exception response failed: errno=%d",errno);
    return n;
}


void modbus_process_request(int sock,const uint8_t *req,int n,const struct sockaddr_in *client,socklen_t alen) 
{
    uint8_t response[MAX_MODBUS_ADU];
    uint16_t tid,pid,mbap,start,quantity;
    uint8_t uid,fc;
    int response_length;
    if(n<10){ESP_LOGW(TAG,"Request too short: %d bytes",n);return;}
    if(!modbus_validate_crc(req,(size_t)n)){ESP_LOGW(TAG,"Invalid request CRC. Packet discarded.");return;}
    ESP_LOGI(TAG,"Request CRC validation successful");
    tid=((uint16_t)req[0]<<8)|req[1];
    pid=((uint16_t)req[2]<<8)|req[3];
    mbap=((uint16_t)req[4]<<8)|req[5];
    uid=req[6]; fc=req[7];
    if(pid!=0){ESP_LOGW(TAG,"Invalid protocol ID");return;}
    if(mbap<4||mbap>MAX_MODBUS_ADU-6||n!=(int)(6+mbap)){ESP_LOGW(TAG,"Invalid MBAP length");return;}
    if(uid!=MODBUS_UNIT_ID){ESP_LOGW(TAG,"Invalid Unit ID: %u",uid);return;}
    if(fc!=0x03){send_exception(sock,req,client,alen,fc,0x01);return;}
    if(n!=14||mbap!=8){send_exception(sock,req,client,alen,fc,0x03);return;}
    start=((uint16_t)req[8]<<8)|req[9];
    quantity=((uint16_t)req[10]<<8)|req[11];
    if(quantity==0||quantity>125){send_exception(sock,req,client,alen,fc,0x03);return;}
    if(start>=REGISTER_COUNT||quantity>(REGISTER_COUNT-start)){
        send_exception(sock,req,client,alen,fc,0x02);return;
    }
    response[0]=req[0];response[1]=req[1];response[2]=0;response[3]=0;
    mbap=5+(quantity*2);
    response[4]=(uint8_t)(mbap>>8);response[5]=(uint8_t)mbap;
    response[6]=uid;response[7]=fc;response[8]=(uint8_t)(quantity*2);
    for(uint16_t i=0;i<quantity;i++){
        uint16_t v=holding_registers[start+i];
        response[9+i*2]=(uint8_t)(v>>8);response[10+i*2]=(uint8_t)v;
    }
    response_length=9+(quantity*2);
    modbus_append_crc(response,(size_t)response_length);
    response_length+=2;
    int sent=sendto(sock,response,response_length,0,(const struct sockaddr *)client,alen);
    if(sent!=response_length){ESP_LOGE(TAG,"UDP response failed: errno=%d",errno);return;}
    ESP_LOGI(TAG,"Response sent successfully | TID=%u | Temperature=%.1f C | Humidity=%.1f %%",
      tid,holding_registers[0]/10.0f,holding_registers[1]/10.0f);
    ESP_LOGI(TAG,"Response CRC appended successfully");
}
