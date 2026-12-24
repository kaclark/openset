#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "render.h"
#include "sqlite_abi.h"

/* A compiler for the finite, executable subset of Typst math documented in README. */
#define LIMIT 100000
typedef enum { T_END, T_INT, T_STR, T_ID, T_LP, T_RP, T_LB, T_RB,
  T_LC, T_RC, T_COMMA, T_COLON, T_BAR, T_PLUS, T_MINUS, T_STAR,
  T_SLASH, T_MOD, T_EQ, T_NE, T_LT, T_LE, T_GT, T_GE, T_IN,
  T_AND, T_OR, T_NOT, T_ASSIGN } Tok;
typedef struct { Tok t; char *s; long long n; size_t pos; } Token;
typedef struct { const char *src; size_t at; Token cur; } Parser;
static void die(const char *fmt, ...) {
  va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a);
  fputc('\n', stderr); exit(1);
}
static void *xcalloc(size_t n, size_t s) { void *p = calloc(n, s); if (!p) die("out of memory"); return p; }
static char *slice(const char *s, size_t n) { char *p = xcalloc(n+1, 1); memcpy(p,s,n); return p; }
static void next(Parser *p) {
  free(p->cur.s); p->cur.s = NULL;
  const char *s=p->src; while (isspace((unsigned char)s[p->at])) p->at++;
  size_t i=p->at; p->cur.pos=i; unsigned char c=(unsigned char)s[i];
  if (!c) { p->cur.t=T_END; return; }
  if (isdigit(c)) {
    long long v=0; while (isdigit((unsigned char)s[p->at])) {
      int d=s[p->at++]-'0'; if (v>(LLONG_MAX-d)/10) die("integer overflow at column %zu",i+1); v=v*10+d;
    } p->cur.t=T_INT; p->cur.n=v; return;
  }
  if (isalpha(c)||c=='_') {
    p->at++; while (isalnum((unsigned char)s[p->at])||s[p->at]=='_') p->at++;
    p->cur.s=slice(s+i,p->at-i);
    p->cur.t=!strcmp(p->cur.s,"in")?T_IN:!strcmp(p->cur.s,"and")?T_AND:
      !strcmp(p->cur.s,"or")?T_OR:!strcmp(p->cur.s,"not")?T_NOT:T_ID; return;
  }
  if (c=='"') {
    p->at++;char *decoded=xcalloc(strlen(s+p->at)+1,1);size_t used=0;
    while (s[p->at] && s[p->at]!='"') {
      char ch=s[p->at++];
      if(ch=='\\'){
        ch=s[p->at++];
        if(ch=='n')ch='\n';else if(ch=='r')ch='\r';else if(ch=='t')ch='\t';
        else if(ch!='\\'&&ch!='"')die("invalid string escape at column %zu",p->at);
      }
      if(!ch)die("unterminated string at column %zu",i+1);
      decoded[used++]=ch;
    }
    if (!s[p->at]) die("unterminated string at column %zu",i+1);
    p->cur.s=decoded;p->at++;p->cur.t=T_STR;return;
  }
  p->at++; if (s[p->at]=='=' && (c=='='||c=='!'||c=='<'||c=='>')) {
    p->at++; p->cur.t=c=='='?T_EQ:c=='!'?T_NE:c=='<'?T_LE:T_GE; return;
  }
  switch(c) {
    case '(':p->cur.t=T_LP;break; case ')':p->cur.t=T_RP;break;
    case '[':p->cur.t=T_LB;break; case ']':p->cur.t=T_RB;break;
    case '{':p->cur.t=T_LC;break; case '}':p->cur.t=T_RC;break;
    case ',':p->cur.t=T_COMMA;break; case ':':p->cur.t=T_COLON;break;
    case '|':p->cur.t=T_BAR;break; case '+':p->cur.t=T_PLUS;break;
    case '-':p->cur.t=T_MINUS;break; case '*':p->cur.t=T_STAR;break;
    case '/':p->cur.t=T_SLASH;break; case '%':p->cur.t=T_MOD;break;
    case '=':p->cur.t=T_EQ;break; case '!':p->cur.t=T_NOT;break;
    case '<':p->cur.t=T_LT;break; case '>':p->cur.t=T_GT;break;
    default:die("unsupported character '%c' at column %zu",c,i+1);
  }
}
static void need(Parser *p, Tok t) { if(p->cur.t!=t) die("syntax error at column %zu",p->cur.pos+1); next(p); }
typedef enum { N_INT,N_STR,N_NAME,N_UNARY,N_BINARY,N_CALL,N_LIST,N_SET,N_DICT,N_COMP } Kind;
typedef struct Node Node;
typedef struct { char *name; Node *domain; Node *filter; } Clause;
struct Node { Kind k; Tok op; long long n; char *s; Node *a,*b; Node **items; size_t count;
  Clause *clauses; size_t nc; Kind collection; };
static Node *node(Kind k) { Node *n=xcalloc(1,sizeof(*n)); n->k=k; return n; }
static void add_node(Node *n,Node *v) { n->items=realloc(n->items,(n->count+1)*sizeof(*n->items)); if(!n->items)die("out of memory");n->items[n->count++]=v; }
static void add_clause(Node *n,Clause c) { n->clauses=realloc(n->clauses,(n->nc+1)*sizeof(c));if(!n->clauses)die("out of memory");n->clauses[n->nc++]=c; }
static Node *expr(Parser *p,int minprec);
static int prec(Tok t) { switch(t) {case T_OR:return 1;case T_AND:return 2;
  case T_EQ:case T_NE:case T_LT:case T_LE:case T_GT:case T_GE:case T_IN:return 3;
  case T_PLUS:case T_MINUS:return 4;case T_STAR:case T_SLASH:case T_MOD:return 5;
  default:return 0;} }
static Node *primary(Parser *p) {
  Token t=p->cur; Node *n;
  if(t.t==T_INT) {n=node(N_INT);n->n=t.n;next(p);return n;}
  if(t.t==T_STR) {n=node(N_STR);n->s=strdup(t.s);next(p);return n;}
  if(t.t==T_MINUS||t.t==T_NOT||t.t==T_PLUS) {n=node(N_UNARY);n->op=t.t;next(p);n->a=expr(p,6);return n;}
  if(t.t==T_ID) {
    n=node(N_NAME);n->s=strdup(t.s);next(p);
    if(p->cur.t==T_LP) {Node *call=node(N_CALL);call->s=n->s;free(n);next(p);
      if(p->cur.t!=T_RP) {do {add_node(call,expr(p,1));if(p->cur.t!=T_COMMA)break;next(p);}while(1);}
      need(p,T_RP);return call;}
    return n;
  }
  if(t.t==T_LP) {next(p);n=expr(p,1);need(p,T_RP);return n;}
  if(t.t==T_LB||t.t==T_LC) {
    Tok close=t.t==T_LB?T_RB:T_RC; Kind coll=t.t==T_LB?N_LIST:N_SET;
    next(p);n=node(coll);if(p->cur.t==close){next(p);return n;}
    Node *head=expr(p,1),*val=NULL;
    if(p->cur.t==T_COLON) {if(coll==N_LIST)die("dictionary requires braces");next(p);val=expr(p,1);coll=N_DICT;}
    if(p->cur.t==T_BAR) {
      Node *c=node(N_COMP);c->collection=coll;c->a=head;c->b=val;next(p);
      for (;;) {
        /* A clause begins with NAME in EXPR; otherwise it is a filter. */
        if(p->cur.t==T_ID) {
          Parser look=*p;look.cur.s=p->cur.s?strdup(p->cur.s):NULL;next(&look);
          bool gen=look.cur.t==T_IN;free(look.cur.s);
          if(gen) {Clause q={0};q.name=strdup(p->cur.s);next(p);need(p,T_IN);q.domain=expr(p,1);add_clause(c,q);}
          else {Clause q={0};q.filter=expr(p,1);add_clause(c,q);}
        } else {Clause q={0};q.filter=expr(p,1);add_clause(c,q);}
        if(p->cur.t!=T_COMMA)break;
        next(p);
      }
      need(p,close);if(!c->nc||!c->clauses[0].name)die("comprehension requires a generator");free(n);return c;
    }
    if(coll==N_DICT){add_node(n,head);add_node(n,val);n->k=N_DICT;}
    else add_node(n,head);
    while(p->cur.t==T_COMMA) {next(p);if(p->cur.t==close)break;Node *x=expr(p,1);
      if(coll==N_DICT){need(p,T_COLON);add_node(n,x);add_node(n,expr(p,1));}
      else add_node(n,x);}
    need(p,close);return n;
  }
  die("expected expression at column %zu",t.pos+1);return NULL;
}
static Node *expr(Parser *p,int minprec) {Node *a=primary(p);for(;;){int pr=prec(p->cur.t);if(pr<minprec)break;
  Tok op=p->cur.t;next(p);Node *b=expr(p,pr+1),*n=node(N_BINARY);n->op=op;n->a=a;n->b=b;a=n;}return a;}
static Node *compile(const char *s) {Parser p={.src=s};next(&p);Node *n=expr(&p,1);if(p.cur.t!=T_END)die("unexpected input at column %zu",p.cur.pos+1);free(p.cur.s);return n;}
static void free_node(Node *n) {if(!n)return;free(n->s);free_node(n->a);free_node(n->b);
  for(size_t i=0;i<n->count;i++)free_node(n->items[i]);
  free(n->items);
  for(size_t i=0;i<n->nc;i++){free(n->clauses[i].name);free_node(n->clauses[i].domain);free_node(n->clauses[i].filter);}free(n->clauses);free(n);}

typedef enum { V_INT,V_STR,V_SEQ,V_DICT } VKind;
typedef struct Value Value;
struct Value {VKind k;long long i;char *s;Value *a,*b;size_t len;bool set;};
static Value integer(long long i){Value v={.k=V_INT,.i=i};return v;}
static Value sequence(bool set){Value v={.k=V_SEQ,.set=set};return v;}
static void release(Value v) {if(v.k==V_STR)free(v.s);if(v.k==V_SEQ||v.k==V_DICT){for(size_t i=0;i<v.len;i++){release(v.a[i]);if(v.k==V_DICT)release(v.b[i]);}free(v.a);free(v.b);}}
static Value copy(Value v) {Value r=v;if(v.k==V_STR)r.s=strdup(v.s);if(v.k==V_SEQ||v.k==V_DICT){r.a=xcalloc(v.len,sizeof(Value));r.b=v.k==V_DICT?xcalloc(v.len,sizeof(Value)):NULL;for(size_t i=0;i<v.len;i++){r.a[i]=copy(v.a[i]);if(v.k==V_DICT)r.b[i]=copy(v.b[i]);}}return r;}
static bool equal(Value x,Value y) {if(x.k!=y.k)return false;if(x.k==V_INT)return x.i==y.i;if(x.k==V_STR)return !strcmp(x.s,y.s);
  if(x.len!=y.len||(x.k==V_SEQ&&x.set!=y.set))return false;
  if(x.k==V_SEQ&&!x.set){for(size_t i=0;i<x.len;i++)if(!equal(x.a[i],y.a[i]))return false;return true;}
  for(size_t i=0;i<x.len;i++){bool found=false;for(size_t j=0;j<y.len;j++)if(equal(x.a[i],y.a[j])&&(x.k!=V_DICT||equal(x.b[i],y.b[j]))){found=true;break;}
    if(!found)return false;}return true;}
static void append(Value *v,Value x,Value y) {
  if(v->k==V_SEQ&&v->set)for(size_t i=0;i<v->len;i++)if(equal(v->a[i],x)){release(x);return;}
  if(v->k==V_DICT)for(size_t i=0;i<v->len;i++)if(equal(v->a[i],x)){release(v->b[i]);v->b[i]=y;release(x);return;}
  if(v->len>=LIMIT)die("collection exceeds %d elements",LIMIT);
  v->a=realloc(v->a,(v->len+1)*sizeof(Value));if(!v->a)die("out of memory");v->a[v->len]=x;
  if(v->k==V_DICT){v->b=realloc(v->b,(v->len+1)*sizeof(Value));if(!v->b)die("out of memory");v->b[v->len]=y;}v->len++;}
typedef struct Binding Binding;struct Binding{const char *name;Value v;Binding *next;};
static Value lookup(Binding *env,const char *name){for(;env;env=env->next)if(!strcmp(env->name,name))return copy(env->v);die("undefined name: %s",name);return integer(0);}
static long long asint(Value v){if(v.k!=V_INT)die("integer required");return v.i;}
static bool truth(Value v){return v.k==V_INT?v.i!=0:v.k==V_STR?v.s[0]!=0:v.len!=0;}
static Value eval(Node *n,Binding *env);
static void relation(Value v){if(v.k!=V_SEQ||!v.set)die("relation must be a set of tuples");
  size_t arity=v.len?v.a[0].len:0;
  for(size_t i=0;i<v.len;i++)if(v.a[i].k!=V_SEQ||v.a[i].set||v.a[i].len!=arity)die("relation rows must be lists of equal length");}
static size_t index_arg(Node *n,Binding *env,size_t rowlen){Value v=eval(n,env);long long index=asint(v);release(v);
  if(index<0||(unsigned long long)index>=rowlen)die("relation column index out of range");
  return (size_t)index;}
static Value sqlite_relation(Node *n,Binding *env){
  if(n->count!=2)die("sqlite expects database path and SELECT query");
  Value path=eval(n->items[0],env),query=eval(n->items[1],env);
  if(path.k!=V_STR||query.k!=V_STR)die("sqlite arguments must be strings");
  if(getenv("OPENSET_WEB") && strcmp(path.s,"third_party/mizar/mml.sqlite"))
    die("server SQLite access is limited to the public Mizar library");
  const char *sql=query.s;while(isspace((unsigned char)*sql))sql++;
  if(strncasecmp(sql,"select",6)&&strncasecmp(sql,"with",4))die("sqlite accepts SELECT or WITH queries only");
  sqlite3 *db=NULL;
  if(sqlite3_open_v2(path.s,&db,SQ_OPEN_READONLY,NULL)!=SQ_OK)
    die("cannot open SQLite database %s: %s",path.s,db?sqlite3_errmsg(db):"out of memory");
  sqlite3_stmt *stmt=NULL;const char *tail=NULL;
  if(sqlite3_prepare_v2(db,query.s,-1,&stmt,&tail)!=SQ_OK)die("SQLite query error: %s",sqlite3_errmsg(db));
  while(tail&&isspace((unsigned char)*tail))tail++;
  if(!stmt||!sqlite3_stmt_readonly(stmt)||(tail&&*tail))die("sqlite requires one read-only query");
  int columns=sqlite3_column_count(stmt);if(columns<1)die("SQLite query must return columns");
  Value out=sequence(true);int status;
  while((status=sqlite3_step(stmt))==SQ_ROW){Value row=sequence(false);
    for(int col=0;col<columns;col++){
      Value v;
      if(sqlite3_column_type(stmt,col)==SQ_INTEGER)v=integer((long long)sqlite3_column_int64(stmt,col));
      else if(sqlite3_column_type(stmt,col)==SQ_TEXT){
        const unsigned char *data=sqlite3_column_text(stmt,col);int bytes=sqlite3_column_bytes(stmt,col);
        if(memchr(data,0,(size_t)bytes))die("SQLite text with embedded NUL is unsupported");
        v=(Value){.k=V_STR,.s=slice((const char*)data,(size_t)bytes)};
      }else die("SQLite columns must be integers or text (no NULL, REAL, or BLOB)");
      append(&row,v,integer(0));
    }append(&out,row,integer(0));
  }
  if(status!=SQ_DONE)die("SQLite query failed: %s",sqlite3_errmsg(db));
  sqlite3_finalize(stmt);sqlite3_close(db);release(path);release(query);return out;
}
static Value call(Node *n,Binding *env) {
  if(!strcmp(n->s,"sqlite"))return sqlite_relation(n,env);
  if(!strcmp(n->s,"domain")){
    if(n->count!=1)die("domain expects one relation");
    Value base=eval(n->items[0],env);relation(base);
    Value out=sequence(true);for(size_t i=0;i<base.len;i++)for(size_t j=0;j<base.a[i].len;j++)append(&out,copy(base.a[i].a[j]),integer(0));
    release(base);return out;
  }
  if(!strcmp(n->s,"holds")){
    if(n->count<2)die("holds expects a relation and tuple fields");
    Value base=eval(n->items[0],env);relation(base);
    Value row=sequence(false);for(size_t i=1;i<n->count;i++)append(&row,eval(n->items[i],env),integer(0));
    bool found=false;for(size_t i=0;i<base.len;i++)if(equal(row,base.a[i])){found=true;break;}
    release(row);release(base);return integer(found);
  }
  if(!strcmp(n->s,"exists")||!strcmp(n->s,"forall")){
    if(n->count!=3||n->items[0]->k!=N_NAME)die("quantifier syntax: exists(variable, domain, predicate)");
    Value domain=eval(n->items[1],env);if(domain.k!=V_SEQ)die("quantifier domain must be a list or set");
    bool every=!strcmp(n->s,"forall"),result=every;
    for(size_t i=0;i<domain.len;i++){
      Binding bound={.name=n->items[0]->s,.v=domain.a[i],.next=env};Value predicate=eval(n->items[2],&bound);
      bool test=truth(predicate);release(predicate);
      if((every&&!test)||(!every&&test)){result=test;break;}
    }
    release(domain);return integer(result);
  }
  if(!strcmp(n->s,"project")){
    if(n->count<2)die("project expects a relation and column indexes");
    Value base=eval(n->items[0],env);relation(base);
    Value out=sequence(true);for(size_t i=0;i<base.len;i++){Value row=sequence(false);
      for(size_t j=1;j<n->count;j++){size_t col=index_arg(n->items[j],env,base.a[i].len);append(&row,copy(base.a[i].a[col]),integer(0));}
      append(&out,row,integer(0));}release(base);return out;
  }
  if(!strcmp(n->s,"select_eq")){
    if(n->count!=3)die("select_eq expects relation, column, value");
    Value base=eval(n->items[0],env);relation(base);
    Value wanted=eval(n->items[2],env),out=sequence(true);
    for(size_t i=0;i<base.len;i++){size_t col=index_arg(n->items[1],env,base.a[i].len);
      if(equal(base.a[i].a[col],wanted))append(&out,copy(base.a[i]),integer(0));}
    release(wanted);release(base);return out;
  }
  if(!strcmp(n->s,"join_eq")){
    if(n->count!=4)die("join_eq expects left, left-column, right, right-column");
    Value left=eval(n->items[0],env),right=eval(n->items[2],env);relation(left);relation(right);
    Value out=sequence(true);
    for(size_t i=0;i<left.len;i++)for(size_t j=0;j<right.len;j++){
      size_t lc=index_arg(n->items[1],env,left.a[i].len),rc=index_arg(n->items[3],env,right.a[j].len);
      if(!equal(left.a[i].a[lc],right.a[j].a[rc]))continue;
      Value row=sequence(false);for(size_t k=0;k<left.a[i].len;k++)append(&row,copy(left.a[i].a[k]),integer(0));
      for(size_t k=0;k<right.a[j].len;k++)append(&row,copy(right.a[j].a[k]),integer(0));
      append(&out,row,integer(0));
    }release(left);release(right);return out;
  }
  if(!strcmp(n->s,"range")) {if(n->count<1||n->count>3)die("range expects 1 to 3 arguments");
    long long a=0,b=0,step=1;Value t=eval(n->items[0],env);b=asint(t);release(t);
    if(n->count>=2){a=b;t=eval(n->items[1],env);b=asint(t);release(t);}
    if(n->count==3){t=eval(n->items[2],env);step=asint(t);release(t);}if(!step)die("range step cannot be zero");
    Value r=sequence(false);for(long long i=a;(step>0?i<b:i>b);){append(&r,integer(i),integer(0));long long nexti;
      if(__builtin_add_overflow(i,step,&nexti))die("range overflow");
      i=nexti;}return r;
  }
  if(!strcmp(n->s,"len")){if(n->count!=1)die("len expects one argument");Value x=eval(n->items[0],env);if(x.k==V_INT)die("len requires collection or string");long long l=x.k==V_STR?(long long)strlen(x.s):(long long)x.len;release(x);return integer(l);}
  if(!strcmp(n->s,"union")||!strcmp(n->s,"intersection")||!strcmp(n->s,"difference")){
    if(n->count!=2)die("set operation expects two arguments");
    Value a=eval(n->items[0],env),b=eval(n->items[1],env);
    if(a.k!=V_SEQ||b.k!=V_SEQ||!a.set||!b.set)die("set operation requires two sets");
    Value r=sequence(true);
    for(size_t i=0;i<a.len;i++){bool present=false;for(size_t j=0;j<b.len;j++)if(equal(a.a[i],b.a[j]))present=true;
      if((!strcmp(n->s,"union"))||(!strcmp(n->s,"intersection")&&present)||(!strcmp(n->s,"difference")&&!present))append(&r,copy(a.a[i]),integer(0));}
    if(!strcmp(n->s,"union"))for(size_t j=0;j<b.len;j++)append(&r,copy(b.a[j]),integer(0));
    release(a);release(b);return r;
  }
  die("unknown function: %s",n->s);return integer(0);
}
static Value collect(Node *n,Binding *env,size_t at,Value *out){if(at==n->nc){Value x=eval(n->a,env),y=integer(0);if(n->collection==N_DICT)y=eval(n->b,env);append(out,x,y);return integer(0);}
  Clause *c=&n->clauses[at];if(c->name){Value domain=eval(c->domain,env);if(domain.k!=V_SEQ)die("generator domain must be a list or set");
    for(size_t i=0;i<domain.len;i++){Binding b={.name=c->name,.v=domain.a[i],.next=env};collect(n,&b,at+1,out);}release(domain);
  }else{Value v=eval(c->filter,env);if(truth(v))collect(n,env,at+1,out);release(v);}return integer(0);}
static Value eval(Node *n,Binding *env){Value x,y,r;long long z;
  switch(n->k){case N_INT:return integer(n->n);case N_STR:r=(Value){.k=V_STR,.s=strdup(n->s)};return r;
    case N_NAME:if(!strcmp(n->s,"true"))return integer(1);if(!strcmp(n->s,"false"))return integer(0);return lookup(env,n->s);
    case N_CALL:return call(n,env);
    case N_LIST:case N_SET:case N_DICT:r=n->k==N_DICT?(Value){.k=V_DICT}:sequence(n->k==N_SET);
      for(size_t i=0;i<n->count;i+=n->k==N_DICT?2:1){x=eval(n->items[i],env);y=n->k==N_DICT?eval(n->items[i+1],env):integer(0);append(&r,x,y);}return r;
    case N_COMP:r=n->collection==N_DICT?(Value){.k=V_DICT}:sequence(n->collection==N_SET);collect(n,env,0,&r);return r;
    case N_UNARY:x=eval(n->a,env);z=asint(x);release(x);if(n->op==T_MINUS){if(z==LLONG_MIN)die("integer overflow");z=-z;}else if(n->op==T_NOT)z=!z;return integer(z);
    case N_BINARY:break;}
  x=eval(n->a,env);if(n->op==T_AND&&!truth(x)){release(x);return integer(0);}if(n->op==T_OR&&truth(x)){release(x);return integer(1);}
  y=eval(n->b,env);if(n->op==T_AND||n->op==T_OR){r=integer(truth(y));goto done;}
  if(n->op==T_EQ||n->op==T_NE){r=integer(equal(x,y)^(n->op==T_NE));goto done;}
  if(n->op==T_IN){if(y.k!=V_SEQ)die("right side of in must be a list or set");bool hit=false;for(size_t i=0;i<y.len;i++)if(equal(x,y.a[i]))hit=true;r=integer(hit);goto done;}
  if(x.k==V_STR&&y.k==V_STR&&(n->op==T_LT||n->op==T_LE||n->op==T_GT||n->op==T_GE)){
    int cmp=strcmp(x.s,y.s);r=integer(n->op==T_LT?cmp<0:n->op==T_LE?cmp<=0:n->op==T_GT?cmp>0:cmp>=0);goto done;}
  long long a=asint(x),b=asint(y);switch(n->op){
    case T_PLUS:if(__builtin_add_overflow(a,b,&z))die("integer overflow");break;
    case T_MINUS:if(__builtin_sub_overflow(a,b,&z))die("integer overflow");break;
    case T_STAR:if(__builtin_mul_overflow(a,b,&z))die("integer overflow");break;
    case T_SLASH:if(!b)die("division by zero");if(a==LLONG_MIN&&b==-1)die("integer overflow");z=a/b;break;
    case T_MOD:if(!b)die("division by zero");if(a==LLONG_MIN&&b==-1)die("integer overflow");z=a%b;break;
    case T_LT:z=a<b;break;case T_LE:z=a<=b;break;case T_GT:z=a>b;break;case T_GE:z=a>=b;break;
    default:die("invalid binary operator");z=0;}
  r=integer(z);done:release(x);release(y);return r;
}
static void print_to(FILE *f,Value v){if(v.k==V_INT){fprintf(f,"%lld",v.i);return;}if(v.k==V_STR){
    fputc('"',f);for(const unsigned char *p=(const unsigned char*)v.s;*p;p++){
      if(*p=='"'||*p=='\\')fputc('\\',f);
      if(*p=='\n')fputs("\\n",f);else if(*p=='\r')fputs("\\r",f);else if(*p=='\t')fputs("\\t",f);
      else fputc(*p,f);
    }fputc('"',f);return;}
  fputc(v.k==V_DICT||v.set?'{':'[',f);for(size_t i=0;i<v.len;i++){if(i)fprintf(f,", ");print_to(f,v.a[i]);if(v.k==V_DICT){fprintf(f,": ");print_to(f,v.b[i]);}}fputc(v.k==V_DICT||v.set?'}':']',f);}
static RenderRow *rows;
static size_t row_count;
static bool png_mode;
static bool prove_mode;
static FILE *typst_output;
static char *typst_temp_path;
static void cleanup_typst_temp(void){if(typst_temp_path)unlink(typst_temp_path);}
static bool proof_failed;
static size_t proof_count;
static size_t deductive_theorem_count;
typedef struct ProofFact ProofFact;
struct ProofFact { char *name; Node *statement; ProofFact *next; };
static ProofFact *proof_facts;

static bool same_node(const Node *a,const Node *b){
  if(!a||!b)return a==b;
  if(a->k!=b->k||a->op!=b->op||a->n!=b->n||a->count!=b->count||
     a->nc!=b->nc||a->collection!=b->collection)return false;
  if((a->s||b->s)&&(!a->s||!b->s||strcmp(a->s,b->s)))return false;
  if(!same_node(a->a,b->a)||!same_node(a->b,b->b))return false;
  for(size_t i=0;i<a->count;i++)if(!same_node(a->items[i],b->items[i]))return false;
  for(size_t i=0;i<a->nc;i++){
    Clause x=a->clauses[i],y=b->clauses[i];
    if((x.name||y.name)&&(!x.name||!y.name||strcmp(x.name,y.name)))return false;
    if(!same_node(x.domain,y.domain)||!same_node(x.filter,y.filter))return false;
  }
  return true;
}
static const Node *fact(const char *name){
  for(ProofFact *p=proof_facts;p;p=p->next)if(!strcmp(p->name,name))return p->statement;
  die("unknown or later proof reference: %s",name);return NULL;
}
static bool binary(const Node *n,Tok op){return n&&n->k==N_BINARY&&n->op==op;}
static bool proof_term(const Node *n){return n&&(n->k==N_NAME||n->k==N_INT);}
static bool proof_formula(const Node *n){
  if(binary(n,T_EQ))return proof_term(n->a)&&proof_term(n->b);
  if(binary(n,T_AND))return proof_formula(n->a)&&proof_formula(n->b);
  return false;
}
static void check_rule(const char *rule,const char *name,const Node *claim,char *refs[],size_t count){
  const Node *a=count>0?fact(refs[0]):NULL,*b=count>1?fact(refs[1]):NULL;
  bool valid=false;
  if(!strcmp(rule,"refl")&&count==0)
    valid=binary(claim,T_EQ)&&same_node(claim->a,claim->b);
  else if(!strcmp(rule,"exact")&&count==1)
    valid=same_node(claim,a);
  else if(!strcmp(rule,"symm")&&count==1)
    valid=binary(a,T_EQ)&&binary(claim,T_EQ)&&same_node(claim->a,a->b)&&same_node(claim->b,a->a);
  else if(!strcmp(rule,"trans")&&count==2)
    valid=binary(a,T_EQ)&&binary(b,T_EQ)&&binary(claim,T_EQ)&&
      same_node(a->b,b->a)&&same_node(claim->a,a->a)&&same_node(claim->b,b->b);
  else if(!strcmp(rule,"and_intro")&&count==2)
    valid=binary(claim,T_AND)&&same_node(claim->a,a)&&same_node(claim->b,b);
  else if(!strcmp(rule,"and_left")&&count==1)
    valid=binary(a,T_AND)&&same_node(claim,a->a);
  else if(!strcmp(rule,"and_right")&&count==1)
    valid=binary(a,T_AND)&&same_node(claim,a->b);
  else die("unknown proof rule or wrong number of references: %s",rule);
  if(!valid)die("invalid proof step %s: %s does not establish the claim",name,rule);
}
static void deductive_step(const char *name,const char *expression,Node *ast,char *after,bool theorem){
  if(!name||!ast)die("proof step needs a name and claim");
  if(!proof_formula(ast))die("unsupported proof formula in %s (use equality and conjunction of names or integers)",name);
  for(ProofFact *p=proof_facts;p;p=p->next)if(!strcmp(p->name,name))die("duplicate proof name: %s",name);
  if(strncmp(after,"by ",3))die("proof step needs 'by rule [references]'");
  char *comment=strstr(after,"//");if(comment)*comment=0;
  char *save=NULL,*rule=strtok_r(after+3," ,\t",&save),*refs[2]={0};size_t count=0;
  if(!rule)die("missing proof rule for %s",name);
  for(char *part=strtok_r(NULL," ,\t",&save);part;part=strtok_r(NULL," ,\t",&save)){
    if(count==2)die("too many proof references for %s",name);
    refs[count++]=part;
  }
  check_rule(rule,name,ast,refs,count);
  ProofFact *item=xcalloc(1,sizeof(*item));item->name=strdup(name);item->statement=ast;
  item->next=proof_facts;proof_facts=item;
  if(theorem){proof_count++;deductive_theorem_count++;}
  if(typst_output){
    fprintf(typst_output,"== %s `",theorem?"Theorem":"Step");
    fputs(name,typst_output);
    fprintf(typst_output,"`\n\n$ %s $\n\n*Rule:* `",expression);
    fputs(rule,typst_output);fputs("`",typst_output);
    if(count){fputs(" from ",typst_output);for(size_t i=0;i<count;i++)fprintf(typst_output,"%s`%s`",i?", ":"",refs[i]);}
    fputs(".\n\n",typst_output);
  }
  if(prove_mode){
    printf("%s %s\nCLAIM %s\n  rule: %s",theorem?"THEOREM":"STEP",name,expression,rule);
    if(count){printf("; from ");for(size_t i=0;i<count;i++)printf("%s%s",i?", ":"",refs[i]);}
    puts("\nVERDICT PROVED\n");
  }
  if(png_mode){
    RenderRow *next=realloc(rows,(row_count+1)*sizeof(*rows));if(!next)die("out of memory");rows=next;
    RenderRow *row=&rows[row_count++];row->binding=false;
    size_t n=strlen(name)+strlen(expression)+20;row->source=xcalloc(n,1);
    snprintf(row->source,n,"%s %s: %s",theorem?"Theorem":"Step",name,expression);
    row->result=strdup("PROVED");
  }
}

static void proof_quantifier(Node *n,Binding *env,int depth){
  if(n->count!=3||n->items[0]->k!=N_NAME)return;
  Value domain=eval(n->items[1],env);
  if(domain.k!=V_SEQ)die("quantifier domain must be a list or set");
  const bool every=!strcmp(n->s,"forall");
  const char *variable=n->items[0]->s;
  printf("%*sdomain %s: ",depth*2+2,"",variable);
  if(domain.len<=32)print_to(stdout,domain);else printf("%zu values",domain.len);
  putchar('\n');
  size_t decisive=domain.len,shown=domain.len<32?domain.len:32;
  for(size_t i=0;i<domain.len;i++){
    Binding bound={.name=variable,.v=domain.a[i],.next=env};
    Value predicate=eval(n->items[2],&bound);bool passed=truth(predicate);release(predicate);
    if(i<shown){
      printf("%*s%s = ",depth*2+2,"",variable);print_to(stdout,domain.a[i]);
      printf(" => %s\n",passed?"true":"false");
      if(depth<2&&i<8&&n->items[2]->k==N_CALL&&
         (!strcmp(n->items[2]->s,"forall")||!strcmp(n->items[2]->s,"exists")))
        proof_quantifier(n->items[2],&bound,depth+1);
    }
    if(decisive==domain.len&&((every&&!passed)||(!every&&passed)))decisive=i;
  }
  printf("%*schecked %zu values",depth*2+2,"",domain.len);
  if(shown<domain.len)printf(" (%zu cases shown)",shown);
  putchar('\n');
  if(decisive<domain.len){
    printf("%*s%s: %s = ",depth*2+2,"",every?"counterexample":"witness",variable);
    print_to(stdout,domain.a[decisive]);putchar('\n');
  }else if(!every)printf("%*sno witness in the finite domain\n",depth*2+2,"");
  release(domain);
}

static void proof_explain(Node *ast,Binding *env,Value result){
  if(ast->k==N_CALL&&(!strcmp(ast->s,"forall")||!strcmp(ast->s,"exists"))){
    proof_quantifier(ast,env,0);return;
  }
  if(ast->k==N_BINARY&&(ast->op==T_EQ||ast->op==T_NE||ast->op==T_LT||
     ast->op==T_LE||ast->op==T_GT||ast->op==T_GE||ast->op==T_IN)){
    if(ast->a->k==N_CALL&&!strcmp(ast->a->s,"len")&&ast->a->count==1){
      Value counted=eval(ast->a->items[0],env);
      printf("  counted: ");print_to(stdout,counted);putchar('\n');release(counted);
    }
    Value left=eval(ast->a,env),right=eval(ast->b,env);
    printf("  left: ");print_to(stdout,left);putchar('\n');
    printf("  right: ");print_to(stdout,right);putchar('\n');
    release(left);release(right);return;
  }
  printf("  evaluated: ");print_to(stdout,result);putchar('\n');
}

static void proof_claim(const char *name,const char *expression,Node *ast,Binding *env,Value result){
  if(name)printf("THEOREM %s\n",name);
  else printf("ASSERTION %zu\n",proof_count);
  printf("CLAIM %s\n",expression);
  proof_explain(ast,env,result);
  printf("VERDICT %s\n\n",truth(result)?"VERIFIED":"FAILED");
}
static void add_render_row(const char *name,const char *expression,Value value,bool binding){
  RenderRow *next=realloc(rows,(row_count+1)*sizeof(*rows));if(!next)die("out of memory");rows=next;
  RenderRow *row=&rows[row_count++];row->binding=binding;
  if(name){size_t length=strlen(name)+strlen(expression)+4;row->source=xcalloc(length,1);snprintf(row->source,length,"%s = %s",name,expression);}
  else row->source=strdup(expression);
  size_t length=0;FILE *stream=open_memstream(&row->result,&length);if(!stream)die("cannot capture result");
  print_to(stream,value);fclose(stream);
}
static char *trim(char *s){while(isspace((unsigned char)*s))s++;size_t n=strlen(s);while(n&&isspace((unsigned char)s[n-1]))s[--n]=0;return s;}
static size_t citation_count=0;
static void cite_mizar(char *input){
  char *comment=strstr(input,"//");if(comment)*comment=0;
  char *citation=trim(input);
  if(strncmp(citation,"MIZAR:",6))die("Mizar citation must start with MIZAR:");
  const char *id=citation+6,*p=id;
  if(!(*p>='A'&&*p<='Z'))die("invalid Mizar article in citation");
  while((*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||*p=='_')p++;
  if(*p++!=':')die("Mizar citation must be ARTICLE:number");
  if(!isdigit((unsigned char)*p))die("invalid Mizar theorem number");
  while(isdigit((unsigned char)*p))p++;
  if(*p)die("unexpected text after Mizar citation");
  const char *statement=NULL;long long line=0;
#ifdef __EMSCRIPTEN__
  FILE *citations=fopen("/mizar-citations.tsv","r");
  if(!citations)die("Mizar citation data unavailable: %s",id);
  char *record=NULL;size_t capacity=0;
  while(getline(&record,&capacity,citations)>=0){
    char *first=strchr(record,'\t');if(!first)continue;*first++=0;
    char *second=strchr(first,'\t');if(!second)continue;*second++=0;
    if(strcmp(record,id))continue;
    statement=strdup(first);line=strtoll(second,NULL,10);break;
  }
  free(record);fclose(citations);
  if(!statement)die("Mizar theorem not found: %s",id);
#else
  const char *path=getenv("OPENSET_MML_DB");if(!path)path="third_party/mizar/mml.sqlite";
  sqlite3 *db=NULL;
  if(sqlite3_open_v2(path,&db,SQ_OPEN_READONLY,NULL)!=SQ_OK)
    die("Mizar index unavailable: %s",path);
  sqlite3_stmt *stmt=NULL;
  if(sqlite3_prepare_v2(db,"SELECT statement,line FROM theorems WHERE id=?",-1,&stmt,NULL)!=SQ_OK)
    die("Mizar index query failed: %s",sqlite3_errmsg(db));
  sqlite3_bind_text(stmt,1,id,-1,NULL);
  if(sqlite3_step(stmt)!=SQ_ROW)die("Mizar theorem not found: %s",id);
  statement=(const char*)sqlite3_column_text(stmt,0);
  line=(long long)sqlite3_column_int64(stmt,1);
#endif
  citation_count++;
  if(prove_mode){
    char *article=slice(id,(size_t)(strchr(id,':')-id));
    for(char *q=article;*q;q++)*q=(char)tolower((unsigned char)*q);
    printf("CITATION MIZAR:%s\nCLAIM %s\n  source: mml/%s.miz:%lld\nVERDICT EXTERNAL\n\n",
           id,statement,article,line);
    free(article);
  }
  if(png_mode){
    RenderRow *next=realloc(rows,(row_count+1)*sizeof(*rows));if(!next)die("out of memory");rows=next;
    RenderRow *row=&rows[row_count++];row->binding=false;
    size_t n=strlen(id)+strlen(statement)+32;row->source=xcalloc(n,1);
    snprintf(row->source,n,"Mizar %s: %s",id,statement);
    row->result=strdup("EXTERNAL CITATION");
  }
  if(typst_output){
    fprintf(typst_output,"*Mizar citation:* `MIZAR:%s` (source line %lld).\n\n",id,line);
  }
#ifdef __EMSCRIPTEN__
  free((char*)statement);
#else
  sqlite3_finalize(stmt);sqlite3_close(db);
#endif
}
static void run_line(char *line,Binding **env){char *s=trim(line);if(!*s||!strncmp(s,"//",2))return;
  if(!strncmp(s,"#cite ",6)){cite_mizar(s+6);return;}
  bool assignment=false,show=true,claim=false,step=false;char *name=NULL,*theorem_name=NULL;
  if(!strncmp(s,"#let ",5)){assignment=true;show=false;s=trim(s+5);char *q=s;if(!isalpha((unsigned char)*q)&&*q!='_')die("invalid binding name");while(isalnum((unsigned char)*q)||*q=='_')q++;name=slice(s,q-s);s=trim(q);if(*s++!='=')die("expected = after binding name");s=trim(s);}
  else if(!strncmp(s,"#eval ",6))s=trim(s+6);
  else if(!strncmp(s,"#assert ",8)){s=trim(s+8);show=false;claim=true;}
  else if(!strncmp(s,"#theorem ",9)||!strncmp(s,"#step ",6)){
    step=!strncmp(s,"#step ",6);s=trim(s+(step?6:9));char *q=s;
    if(!isalpha((unsigned char)*q)&&*q!='_')die("invalid theorem name");
    while(isalnum((unsigned char)*q)||*q=='_')q++;
    theorem_name=slice(s,q-s);s=trim(q);
    if(*s!='=')die("expected = after theorem name");
    s=trim(s+1);show=false;claim=!step;
  }
  if(*s!='$')die("expected Typst math expression enclosed in $...$");
  s++;char *end=strrchr(s,'$');if(!end)die("missing closing $");*end=0;
  char *after=trim(end+1);bool deductive=step||!strncmp(after,"by ",3);
  if(deductive){
    if(!theorem_name)die("only named steps and theorems can use proof rules");
    Node *ast=compile(s);deductive_step(theorem_name,trim(s),ast,after,!step);
    free(theorem_name);return;
  }
  if(*after&&strncmp(after,"//",2))die("unexpected text after equation");
  Node *ast=compile(s);Value v=eval(ast,*env);
  if(png_mode&&!claim)add_render_row(name,trim(s),v,assignment);
  if(prove_mode&&claim){
    proof_count++;proof_claim(theorem_name,trim(s),ast,*env,v);
    if(!truth(v))proof_failed=true;
  }
  if(assignment){Binding *b=xcalloc(1,sizeof(*b));b->name=name;b->v=v;b->next=*env;*env=b;}
  else {if(claim&&!truth(v)&&!prove_mode)die("assertion failed: %s",s);if(show&&!png_mode&&!prove_mode&&!typst_output){print_to(stdout,v);putchar('\n');}release(v);}
  free(theorem_name);free_node(ast);
}
#ifndef __EMSCRIPTEN__
static void check_proof(FILE *f) {
  char script[PATH_MAX];
  ssize_t n = readlink("/proc/self/exe", script, sizeof(script)-1);
  if(n < 0) die("cannot locate OpenSet");
  script[n] = 0;
  char *name = strrchr(script, '/');
  if(!name || (size_t)(name-script)+sizeof("/src/deduction.py") > sizeof(script)) die("invalid OpenSet path");
  strcpy(name, "/src/deduction.py");
  // The first line has been consumed. Keep pipe input and files identical,
  // including any buffered bytes after the marker.
  char body[32769];
  size_t used=fread(body,1,sizeof(body),f);
  if(ferror(f) || used>32768 || memchr(body,0,used)) die("invalid or oversized proof");
  FILE *copy=tmpfile();
  if(!copy || fwrite(body,1,used,copy)!=used || fseek(copy,0,SEEK_SET) ||
     dup2(fileno(copy),STDIN_FILENO)<0) die("cannot read proof");
  execlp("python3","python3","-I",script,"--body",(char *)NULL);
  die("cannot start OpenSet proof checker");
}
#endif

int main(int argc,char **argv){const char *input=NULL,*output=NULL;
  if(argc==2)input=argv[1];else if(argc==3&&!strcmp(argv[1],"--prove")){prove_mode=true;input=argv[2];}
  else if(argc==4&&!strcmp(argv[1],"--png")){png_mode=true;input=argv[2];output=argv[3];}
  else if(argc==4&&!strcmp(argv[1],"--export-typst")){input=argv[2];output=argv[3];}
  else {fprintf(stderr,"usage: %s program.typ | %s --prove program.typ | %s --png program.typ output.png | %s --export-typst program.typ proof.typ\n",argv[0],argv[0],argv[0],argv[0]);return 2;}
  FILE *f=!strcmp(input,"-")?stdin:fopen(input,"r");if(!f)die("cannot open %s",input);
  if(output&&!png_mode){
    typst_temp_path=xcalloc(strlen(output)+8,1);sprintf(typst_temp_path,"%s.XXXXXX",output);
    int fd=mkstemp(typst_temp_path);if(fd<0)die("cannot write %s",output);
    atexit(cleanup_typst_temp);
    typst_output=fdopen(fd,"w");if(!typst_output)die("cannot open %s",output);
    fputs("= OpenSet deductive proof\n\n",typst_output);
  }
  char *line=NULL;size_t cap=0;Binding *env=NULL;
#ifndef __EMSCRIPTEN__
  if(!output){
    if(getline(&line,&cap,f)>=0){
      const char *start=line+strspn(line," \t");
      if(!strncmp(start,"#proof",6) && !start[6+strspn(start+6," \t\r\n")]){
        check_proof(f);
      }
      run_line(line,&env);
    }
  }
#endif
  while(getline(&line,&cap,f)>=0)run_line(line,&env);
  free(line);if(f!=stdin)fclose(f);
  if(png_mode)render_png(output,rows,row_count);
  if(typst_output){
    if(!deductive_theorem_count)die("no deductive theorem to export");
    if(fclose(typst_output))die("cannot finish %s",output);
    typst_output=NULL;
    if(rename(typst_temp_path,output))die("cannot install %s",output);
    free(typst_temp_path);typst_temp_path=NULL;
  }
  if(prove_mode&&!proof_count&&!citation_count)puts("No claims to verify. Add #assert or #theorem to the source.");
  for(size_t i=0;i<row_count;i++){free(rows[i].source);free(rows[i].result);}free(rows);
  while(proof_facts){ProofFact *next=proof_facts->next;free(proof_facts->name);free_node(proof_facts->statement);free(proof_facts);proof_facts=next;}
  while(env){Binding *next=env->next;release(env->v);free((char*)env->name);free(env);env=next;}return proof_failed?1:0;}
