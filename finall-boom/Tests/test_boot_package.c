#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "boot_secure.h"
#include "boot_contract.h"

static unsigned char *read_file(const char *directory,const char *name,size_t *size)
{
    char path[2048]; FILE *file; unsigned char *data;
    snprintf(path,sizeof(path),"%s/%s",directory,name);
    file=fopen(path,"rb"); assert(file);
    fseek(file,0,SEEK_END); *size=(size_t)ftell(file); rewind(file);
    data=(unsigned char *)malloc(*size); assert(data);
    assert(fread(data,1,*size,file)==*size); fclose(file); return data;
}
int main(int argc,char **argv)
{
    BootSecurePackage package; BootDeviceIdentity identity;
    BootRecipientRecord recipient; BootRecipientHeader header;
    BootGcmAuth auth; BootGcmCtr ctr; BootSha256 sha;
    unsigned char *data,*cipher,*plain,*expected;
    unsigned char key[32],content_key[32],lookup[16],aad[57],tag[16],digest[32];
    size_t size,cipher_size,expected_size,offset,chunk; unsigned slot,found=0;
    assert(argc==3 && BootCrypto_SelfTest() && BootSecure_SignatureSelfTest());
    data=read_file(argv[1],"UPDATE.SEC",&size); assert(size==sizeof(package));
    memcpy(&package,data,size); free(data);
    assert(BootSecure_VerifyManifest(&package));
    package.model=0x4A563031; assert(!BootSecure_VerifyManifest(&package));
    package.model=BOOT_MODEL; package.signature[0]^=1;
    assert(!BootSecure_VerifyManifest(&package)); package.signature[0]^=1;
    data=read_file(argv[2],"identity.bin",&size); assert(size==sizeof(identity));
    memcpy(&identity,data,size); free(data);
    BootSecure_RecipientLookup(&identity,package.release,lookup);
    BootSecure_DeriveKek(&identity,key);
    data=read_file(argv[1],"DEVICES.SEC",&size);
    memcpy(&header,data,sizeof(header)); assert(header.model==BOOT_MODEL);
    BootCrypto_Sha256Init(&sha); BootCrypto_Sha256Update(&sha,data,(uint32_t)size);
    BootCrypto_Sha256Final(&sha,digest); assert(!memcmp(digest,package.recipients_sha256,32));
    for(offset=sizeof(header);offset<size;offset+=sizeof(recipient)) {
        memcpy(&recipient,data+offset,sizeof(recipient));
        if(!memcmp(lookup,recipient.lookup,16)) { found=1; break; }
    }
    free(data); assert(found);
    BootSecure_BuildRecipientAad(&identity,&package,lookup,aad);
    BootCrypto_GcmAuthInit(&auth,key,recipient.nonce,aad,52);
    BootCrypto_GcmAuthUpdate(&auth,recipient.wrapped_key,32);
    BootCrypto_GcmAuthFinish(&auth,tag); assert(!memcmp(tag,recipient.tag,16));
    BootCrypto_GcmCtrInit(&ctr,key,recipient.nonce);
    BootCrypto_GcmCtrCrypt(&ctr,recipient.wrapped_key,content_key,32);
    for(slot=0;slot<2;slot++) {
        cipher=read_file(argv[1],slot?"APP_B.ENC":"APP_A.ENC",&cipher_size);
        expected=read_file(argv[2],slot?"app_b.bin":"app_a.bin",&expected_size);
        assert(cipher_size==expected_size); plain=(unsigned char *)malloc(cipher_size); assert(plain);
        BootSecure_BuildImageAad(&package,slot,aad);
        BootCrypto_GcmAuthInit(&auth,content_key,slot?package.nonce_b:package.nonce_a,aad,57);
        BootCrypto_GcmCtrInit(&ctr,content_key,slot?package.nonce_b:package.nonce_a);
        for(offset=0;offset<cipher_size;offset+=chunk) {
            chunk=cipher_size-offset; if(chunk>31)chunk=31;
            BootCrypto_GcmAuthUpdate(&auth,cipher+offset,(uint32_t)chunk);
            BootCrypto_GcmCtrCrypt(&ctr,cipher+offset,plain+offset,(uint32_t)chunk);
        }
        BootCrypto_GcmAuthFinish(&auth,tag);
        assert(!memcmp(tag,slot?package.tag_b:package.tag_a,16));
        assert(!memcmp(plain,expected,cipher_size));
        free(cipher);free(plain);free(expected);
    }
    puts("PASS: production C signature, model isolation, key derivation, envelope and both App decryptions");
    return 0;
}
