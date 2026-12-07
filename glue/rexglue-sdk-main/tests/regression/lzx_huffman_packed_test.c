#define main old_test_main
#include "lzx_huffman_table_test.c"
#undef main

#define TABLEBITS(tbl) 12
#define MAXSYMBOLS(tbl) nsyms
#define HUFF_TABLE(tbl, idx) table[idx]
#define HUFF_LEN(tbl, idx) lens[idx]
#define HUFF_MAXBITS 16
#define HUFF_ERROR return UINT32_MAX
#define PEEK_BITS(n) (bit_buffer >> (32-(n)))
#define REMOVE_BITS(n) ((bit_buffer <<= (n)),(bits_left -= (n)))
#define ENSURE_BITS(n) do { while(bits_left<(n)) { bit_buffer |= (uint32_t)input[cursor++ & 65535] << (16-bits_left); bits_left+=16; } }while(0)
#define HUFF_TRAVERSE(tbl) do { huff_idx = 1 << (32-TABLEBITS(tbl)); do { if((huff_idx >>= 1)==0) HUFF_ERROR; huff_sym=HUFF_TABLE(tbl,(huff_sym<<1)|((bit_buffer&huff_idx)?1:0)); }while(huff_sym>=MAXSYMBOLS(tbl)); }while(0)
#define ORIGINAL_READ(tbl,var) do { ENSURE_BITS(HUFF_MAXBITS); huff_sym=HUFF_TABLE(tbl,PEEK_BITS(TABLEBITS(tbl))); if(huff_sym>=MAXSYMBOLS(tbl)) HUFF_TRAVERSE(tbl); (var)=huff_sym; huff_idx=HUFF_LEN(tbl,huff_sym); REMOVE_BITS(huff_idx); }while(0)
static uint16_t input[65536];
struct state {uint32_t buffer,cursor;int bits;};
#define DECLARE_STATE uint32_t bit_buffer=s->buffer,cursor=s->cursor; int bits_left=s->bits,huff_idx; unsigned short huff_sym; unsigned value
#define SAVE_STATE s->buffer=bit_buffer;s->cursor=cursor;s->bits=bits_left
static uint32_t read_old(const unsigned short*table,const unsigned char*lens,unsigned nsyms,struct state*s){DECLARE_STATE;ORIGINAL_READ(T,value);SAVE_STATE;return value;}
static uint32_t read_new(const unsigned short*table,const unsigned char*lens,unsigned nsyms,struct state*s){DECLARE_STATE;REX_LZX_READ_PACKED_HUFFSYM(T,value);SAVE_STATE;return value;}
static void check_table(unsigned n){
 memset(a,0xA5,sizeof a);memset(b,0xA5,sizeof b);
 int x=original(n,12,l,a),y=rex_lzx_make_packed_decode_table(n,12,l,b);assert(x==y);
 for(unsigned j=0;j<sizeof(a)/sizeof(a[0]);j++){
   unsigned expected=a[j];if(j<4096 && expected<n){assert(l[expected]>=1 && l[expected]<=12);expected|=(l[expected]+1u)<<12;}
   assert(expected==b[j]);
 }
 if(!x){
  for(unsigned j=0;j<65536;j+=1){struct state s={j<<16,0,16},t=s;unsigned u=read_old(a,l,n,&s),v=read_new(b,l,n,&t);assert(u==v && u!=UINT32_MAX);assert(s.buffer==t.buffer && s.cursor==t.cursor && s.bits==t.bits);}
  struct state s={0},t={0};for(unsigned j=0;j<4096;j++){assert(read_old(a,l,n,&s)==read_new(b,l,n,&t));assert(s.buffer==t.buffer && s.cursor==t.cursor && s.bits==t.bits);}
 }
}
static void verify_packed(void){
 for(unsigned j=0;j<65536;j++)input[j]=(uint16_t)rnd();
 for(unsigned t=0;t<240;t++){unsigned n=t%2?2576:250;lengths(l,n,2+rnd()%(n-1));check_table(n);}
 for(unsigned t=0;t<40;t++){unsigned n=t%2?2576:250;memset(l,0,n);for(unsigned k=0;k<15;k++)l[k]=(unsigned char)(k+1);l[15]=l[16]=16;for(unsigned k=n-1;k;k--){unsigned j=rnd()%(k+1);unsigned char x=l[k];l[k]=l[j];l[j]=x;}check_table(n);}
 for(unsigned t=0;t<4000;t++){unsigned n=t%2?2576:250;lengths(l,n,2+rnd()%(n-1));switch(t%4){case 0:memset(l,0,n);break;case 1:l[rnd()%n]=17;break;case 2:l[rnd()%n]=1;break;case 3:l[rnd()%n]=0;break;}memset(a,0xA5,sizeof a);memset(b,0xA5,sizeof b);assert(original(n,12,l,a)==rex_lzx_make_packed_decode_table(n,12,l,b));for(unsigned j=0;j<sizeof(a)/sizeof(a[0]);j++){unsigned expected=a[j];if(j<4096&&expected<n)expected|=(l[expected]+1u)<<12;assert(expected==b[j]);}}
 puts("280 complete trees, 18,350,080 exhaustive prefixes + 1,146,880 sequential symbols; 4000 malformed-length variants passed");
}
#define BENCH(fn, tab) do {const unsigned short *table=tab;const unsigned char *lens=l;unsigned nsyms=n;uint32_t bit_buffer=0,cursor=0;int bits_left=0,huff_idx;unsigned short huff_sym;unsigned value;uint32_t sum=0;clock_t st=clock();for(unsigned i=0;i<10000000;i++){fn(T,value);sum+=value;}sink=sum;return 1000.0*(clock()-st)/CLOCKS_PER_SEC;}while(0)
static double old_bench(unsigned n){BENCH(ORIGINAL_READ,a);}
static double new_bench(unsigned n){BENCH(REX_LZX_READ_PACKED_HUFFSYM,b);}
int main(int argc,char **argv){(void)argv;if(argc==1){verify_packed();return 0;}for(unsigned j=0;j<65536;j++)input[j]=(uint16_t)rnd();unsigned leaves[]={250,320,650,1800};for(unsigned k=0;k<4;k++){unsigned n=k?2576:250;lengths(l,n,leaves[k]);assert(!original(n,12,l,a));assert(!rex_lzx_make_packed_decode_table(n,12,l,b));printf("%u/%u:",n,leaves[k]);for(unsigned t=0;t<5;t++){double x,y;if(t%2){y=new_bench(n);x=old_bench(n);}else{x=old_bench(n);y=new_bench(n);}printf(" %.2f/%.2f",x,y);}puts("");}return 0;}
