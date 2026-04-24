#include <bits/stdc++.h>
using namespace std;

// Minimal persistent KV store using single file per domain, respecting file count limits.
// We keep accounts, books and transactions in three files.

struct Account {
    string userid;
    string password;
    string username;
    int privilege{};
};

struct Book {
    string ISBN;
    string name;
    string author;
    string keyword;
    double price{};
    long long stock{};
};

struct Txn { // income positive, expense negative
    double income{};
    double expense{};
};

static const string ACC_FILE = "accounts.db";
static const string BOOK_FILE = "books.db";
static const string TXN_FILE = "transactions.db";

// Simple serialization: one record per line, fields tab-separated, with escaping for tabs and newlines
static string esc(const string &s){
    string r;
    for(char c: s){
        if(c=='\t') r += "\\t";
        else if(c=='\n') r += "\\n";
        else r += c;
    }
    return r;
}
static string unesc(const string &s){
    string r;
    for(size_t i=0;i<s.size();++i){
        if(s[i]=='\\' && i+1<s.size()){
            char n=s[i+1];
            if(n=='t'){ r+='\t'; ++i; continue; }
            if(n=='n'){ r+='\n'; ++i; continue; }
        }
        r+=s[i];
    }
    return r;
}

static vector<string> split_tab(const string &line){
    vector<string> v; string cur; for(char c: line){ if(c=='\t'){ v.push_back(cur); cur.clear(); } else cur+=c; } v.push_back(cur); return v; }

static void load_accounts(unordered_map<string,Account> &m){
    m.clear();
    ifstream fin(ACC_FILE);
    if(!fin.good()) return;
    string line; while(getline(fin,line)){
        if(line.empty()) continue;
        auto t=split_tab(line);
        if(t.size()<4) continue;
        Account a; a.userid=unesc(t[0]); a.password=unesc(t[1]); a.username=unesc(t[2]); a.privilege=stoi(t[3]);
        m[a.userid]=a;
    }
}
static void save_accounts(const unordered_map<string,Account> &m){
    ofstream fout(ACC_FILE, ios::trunc);
    for(auto &p: m){
        const Account &a=p.second;
        fout<<esc(a.userid)<<'\t'<<esc(a.password)<<'\t'<<esc(a.username)<<'\t'<<a.privilege<<"\n";
    }
}

static void load_books(unordered_map<string,Book> &m){
    m.clear(); ifstream fin(BOOK_FILE); if(!fin.good()) return; string line; while(getline(fin,line)){ if(line.empty()) continue; auto t=split_tab(line); if(t.size()<6) continue; Book b; b.ISBN=unesc(t[0]); b.name=unesc(t[1]); b.author=unesc(t[2]); b.keyword=unesc(t[3]); b.price=stod(t[4]); b.stock=stoll(t[5]); m[b.ISBN]=b; }
}
static void save_books(const unordered_map<string,Book> &m){ ofstream fout(BOOK_FILE, ios::trunc); for(auto &p: m){ const Book &b=p.second; fout<<esc(b.ISBN)<<'\t'<<esc(b.name)<<'\t'<<esc(b.author)<<'\t'<<esc(b.keyword)<<'\t'<<fixed<<setprecision(2)<<b.price<<'\t'<<b.stock<<"\n"; } }

static void append_txn(double income, double expense){ ofstream fout(TXN_FILE, ios::app); fout<<fixed<<setprecision(2)<<income<<'\t'<<expense<<"\n"; }
static vector<Txn> load_txn(){ vector<Txn> v; ifstream fin(TXN_FILE); if(!fin.good()) return v; string line; while(getline(fin,line)){ if(line.empty()) continue; auto t=split_tab(line); if(t.size()<2) continue; Txn x; x.income=stod(t[0]); x.expense=stod(t[1]); v.push_back(x);} return v; }

struct Session { string userid; int privilege; string selectedISBN; };

static bool is_visible_ascii_no_quote(const string &s){ for(unsigned char c: s){ if(c<32||c==127||c=='"') return false; } return true; }
static bool is_visible_ascii_no_inv(const string &s){ for(unsigned char c: s){ if(c<32||c==127) return false; } return true; }
static bool is_id_token(const string &s){ if(s.size()>30) return false; for(unsigned char c: s){ if(!(isalnum(c)||c=='_')) return false; } return !s.empty(); }
static bool is_digit_token(const string &s){ if(s.empty()||s.size()>10) return false; for(char c: s){ if(!isdigit(c)) return false; } if(s.size()>1 && s[0]=='0') return true; return true; }

static void ensure_root(){ unordered_map<string,Account> acc; load_accounts(acc); if(!acc.count("root")){ Account r; r.userid="root"; r.password="sjtu"; r.username="root"; r.privilege=7; acc[r.userid]=r; save_accounts(acc); }
}

static void print_invalid(){ cout<<"Invalid\n"; }

static vector<string> tokenize(const string &line){
    vector<string> out; string cur; bool inq=false; for(size_t i=0;i<line.size();++i){ char c=line[i]; if(inq){ if(c=='"'){ inq=false; out.push_back(cur); cur.clear(); } else cur.push_back(c); }
        else {
            if(isspace((unsigned char)c)){
                if(!cur.empty()){ out.push_back(cur); cur.clear(); }
            } else if(c=='"'){
                if(!cur.empty()){ out.push_back(cur); cur.clear(); }
                inq=true;
            } else {
                cur.push_back(c);
            }
        }
    }
    if(inq){ // unmatched quote -> treat as invalid tokenization by pushing cur as is (will fail later)
        out.clear(); out.push_back("__INVALID__");
    } else {
        if(!cur.empty()) out.push_back(cur);
    }
    return out;
}

int main(){
    ios::sync_with_stdio(false); cin.tie(nullptr);
    ensure_root();
    unordered_map<string,Account> accounts; load_accounts(accounts);
    unordered_map<string,Book> books; load_books(books);
    vector<Session> stack; // login stack

    string line;
    while(true){
        if(!std::getline(cin,line)) break; // EOF
        // ignore lines of only spaces
        bool only_spaces=true; for(char c: line){ if(!isspace((unsigned char)c)){ only_spaces=false; break; } }
        if(only_spaces) continue;

        auto tokens = tokenize(line);
        if(tokens.empty()) continue;
        string cmd = tokens[0];

        auto cur_priv = [&](){ return stack.empty()?0:stack.back().privilege; };
        auto cur_user = [&](){ return stack.empty()?string():stack.back().userid; };

        auto require_priv = [&](int p){ return cur_priv()>=p; };

        if(cmd=="quit"||cmd=="exit"){
            return 0;
        }
        else if(cmd=="su"){
            // su [UserID] ([Password])?
            if(tokens.size()<2 || tokens.size()>3){ print_invalid(); continue; }
            string uid = tokens[1]; string pwd = tokens.size()==3?tokens[2]:string();
            if(!is_id_token(uid)){ print_invalid(); continue; }
            auto it = accounts.find(uid); if(it==accounts.end()){ print_invalid(); continue; }
            bool need_pwd = true; if(!stack.empty() && stack.back().privilege > it->second.privilege) need_pwd=false;
            if(need_pwd){ if(pwd!=it->second.password){ print_invalid(); continue; } }
            Session s; s.userid=uid; s.privilege=it->second.privilege; s.selectedISBN=""; stack.push_back(s);
        }
        else if(cmd=="logout"){
            if(!require_priv(1) || stack.empty()){ print_invalid(); continue; }
            stack.pop_back();
        }
        else if(cmd=="register"){
            // register [UserID] [Password] [Username]
            if(tokens.size()!=4){ print_invalid(); continue; }
            string uid=tokens[1], pwd=tokens[2], uname=tokens[3];
            if(!is_id_token(uid) || !is_id_token(pwd) || !is_visible_ascii_no_inv(uname) || uname.size()>30){ print_invalid(); continue; }
            if(accounts.count(uid)){ print_invalid(); continue; }
            Account a{uid,pwd,uname,1}; accounts[uid]=a; save_accounts(accounts);
        }
        else if(cmd=="passwd"){
            // passwd [UserID] ([CurrentPassword])? [NewPassword]
            if(tokens.size()!=3 && tokens.size()!=4){ print_invalid(); continue; }
            if(!require_priv(1)){ print_invalid(); continue; }
            string uid=tokens[1]; if(!is_id_token(uid)){ print_invalid(); continue; }
            auto it=accounts.find(uid); if(it==accounts.end()){ print_invalid(); continue; }
            string npwd, cpwd;
            if(tokens.size()==3){ // either self change with current pwd omitted only if root
                // format ambiguous; per spec, if current is 7, current pwd can be omitted
                if(cur_priv()==7){ npwd=tokens[2]; }
                else { print_invalid(); continue; }
            } else { cpwd=tokens[2]; npwd=tokens[3]; }
            if(tokens.size()==4){
                if(!(cur_priv()==7 || (!cur_user().empty() && cur_user()==uid))){ // allow changing others only if root; or self with correct current pwd
                    // but spec allows any user change any user's password only if root (omit cpwd) or with correct current pwd maybe? it says change password of specified account; if pwd incorrect, fail; if current is 7, cpwd can be omitted.
                }
            }
            if(tokens.size()==4){ if(cpwd!=it->second.password && cur_priv()!=7){ print_invalid(); continue; } }
            if(!is_id_token(npwd)){ print_invalid(); continue; }
            it->second.password=npwd; save_accounts(accounts);
        }
        else if(cmd=="useradd"){
            // useradd [UserID] [Password] [Privilege] [Username]
            if(tokens.size()!=5){ print_invalid(); continue; }
            if(!require_priv(3)){ print_invalid(); continue; }
            string uid=tokens[1], pwd=tokens[2], pr=tokens[3], uname=tokens[4];
            if(!is_id_token(uid) || !is_id_token(pwd) || pr.size()!=1 || !(pr=="1"||pr=="3"||pr=="7") || !is_visible_ascii_no_inv(uname) || uname.size()>30){ print_invalid(); continue; }
            int prv = pr[0]-'0';
            if(prv>=cur_priv()){ print_invalid(); continue; }
            if(accounts.count(uid)){ print_invalid(); continue; }
            Account a{uid,pwd,uname,prv}; accounts[uid]=a; save_accounts(accounts);
        }
        else if(cmd=="delete"){
            // delete [UserID]
            if(tokens.size()!=2){ print_invalid(); continue; }
            if(!require_priv(7)){ print_invalid(); continue; }
            string uid=tokens[1]; if(!is_id_token(uid)){ print_invalid(); continue; }
            if(!accounts.count(uid)){ print_invalid(); continue; }
            bool logged=false; for(auto &s: stack) if(s.userid==uid){ logged=true; break; }
            if(logged){ print_invalid(); continue; }
            accounts.erase(uid); save_accounts(accounts);
        }
        else if(cmd=="show"){
            if(tokens.size()>=2 && tokens[1]=="finance"){
                if(!require_priv(7)){ print_invalid(); continue; }
                // show finance ([Count])?
                long long cnt=-1; if(tokens.size()>=3){
                    // if next token is a number; there may be exactly 3 tokens with count
                    if(tokens.size()==3){
                        const string &s=tokens[2]; if(!is_digit_token(s)){ print_invalid(); continue; }
                        cnt=stoll(s);
                    } else { print_invalid(); continue; }
                }
                auto tx=load_txn();
                if(cnt==0){ cout<<"\n"; continue; }
                if(cnt>0 && (long long)tx.size()<cnt){ print_invalid(); continue; }
                long long start = cnt<0?0: (long long)tx.size()-cnt;
                double income=0, expense=0; for(long long i=start;i<(long long)tx.size();++i){ income+=tx[i].income; expense+=tx[i].expense; }
                cout<<"+ "<<fixed<<setprecision(2)<<income<<" - "<<fixed<<setprecision(2)<<expense<<"\n";
            } else {
                // show book queries
                if(!require_priv(1)){ print_invalid(); continue; }
                // No filter or one filter among -ISBN=xxx or -name="..." etc. Note: tokens already parsed for quotes.
                vector<Book> res; res.reserve(books.size());
                string val=""; string type="";
                if(tokens.size()==1){ /* all */ }
                else {
                    if(tokens.size()<2){ print_invalid(); continue; }
                    string t1 = tokens[1];
                    auto extract = [&](const string &prefix, size_t idx, string &out)->int{
                        if(idx>=tokens.size()) return 0;
                        if(tokens[idx]==prefix){ if(idx+1>=tokens.size()) return -1; out=tokens[idx+1]; return 2; }
                        if(tokens[idx].rfind(prefix,0)==0){ out=tokens[idx].substr(prefix.size()); return 1; }
                        return 0;
                    };
                    int used=0;
                    if((used=extract("-ISBN=",1,val))>0){ type="isbn"; }
                    else if((used=extract("-name=",1,val))>0){ type="name"; }
                    else if((used=extract("-author=",1,val))>0){ type="author"; }
                    else if((used=extract("-keyword=",1,val))>0){ type="keyword"; }
                    else { print_invalid(); continue; }
                    if(used==-1){ print_invalid(); continue; }
                    if((size_t)used!=tokens.size()-1){ print_invalid(); continue; }
                    if(type=="keyword"){ if(val.find('|')!=string::npos){ print_invalid(); continue; } }
                    if(val.empty()){ print_invalid(); continue; }
                }

                for(auto &p: books){ const Book &b=p.second; bool ok=true; if(type=="isbn"){ ok = (b.ISBN==val); } else if(type=="name"){ ok = (b.name==val); } else if(type=="author"){ ok = (b.author==val); } else if(type=="keyword"){ // need exact segment match
                        // split b.keyword by '|'
                        ok=false; string seg; for(size_t i=0;i<=b.keyword.size();++i){ if(i==b.keyword.size()||b.keyword[i]=='|'){ if(!seg.empty() && seg==val){ ok=true; break; } seg.clear(); } else seg.push_back(b.keyword[i]); }
                    }
                    if(ok) res.push_back(b);
                }
                sort(res.begin(), res.end(), [](const Book &a, const Book &b){ return a.ISBN<b.ISBN; });
                if(res.empty()){ cout<<"\n"; }
                else{
                    for(size_t i=0;i<res.size();++i){ const Book &b=res[i]; cout<<b.ISBN<<"\t"<<b.name<<"\t"<<b.author<<"\t"<<b.keyword<<"\t"<<fixed<<setprecision(2)<<b.price<<"\t"<<b.stock<<"\n"; }
                }
            }
        }
        else if(cmd=="buy"){
            // buy [ISBN] [Quantity]
            if(tokens.size()!=3){ print_invalid(); continue; }
            if(!require_priv(1)){ print_invalid(); continue; }
            string isbn=tokens[1]; string qs=tokens[2]; if(qs.empty()||qs.size()>10||!all_of(qs.begin(),qs.end(),::isdigit)){ print_invalid(); continue; }
            long long q=stoll(qs); if(q<=0){ print_invalid(); continue; }
            auto it=books.find(isbn); if(it==books.end()){ print_invalid(); continue; }
            if(it->second.stock<q){ print_invalid(); continue; }
            it->second.stock-=q; double total = it->second.price*q; cout<<fixed<<setprecision(2)<<total<<"\n"; save_books(books); append_txn(total,0.0);
        }
        else if(cmd=="select"){
            // select [ISBN]
            if(tokens.size()!=2){ print_invalid(); continue; }
            if(!require_priv(3)){ print_invalid(); continue; }
            string isbn=tokens[1]; if(isbn.empty()||isbn.size()>20||!is_visible_ascii_no_inv(isbn)){ print_invalid(); continue; }
            if(stack.empty()){ print_invalid(); continue; }
            stack.back().selectedISBN=isbn;
            if(!books.count(isbn)){ Book b; b.ISBN=isbn; b.name=""; b.author=""; b.keyword=""; b.price=0.0; b.stock=0; books[isbn]=b; save_books(books); }
        }
        else if(cmd=="modify"){
            // modify (-ISBN=[ISBN] | -name="[BookName]" | -author="[Author]" | -keyword="[Keyword]" | -price=[Price])+
            if(!require_priv(3)){ print_invalid(); continue; }
            if(stack.empty()||stack.back().selectedISBN.empty()){ print_invalid(); continue; }
            if(tokens.size()<2){ print_invalid(); continue; }
            // check duplicates
            bool has_isbn=false, has_name=false, has_author=false, has_keyword=false, has_price=false;
            string new_isbn, new_name, new_author, new_keyword; double new_price=0;
            for(size_t i=1;i<tokens.size();){
                auto extract = [&](const string &prefix, size_t idx, string &out)->int{
                    if(idx>=tokens.size()) return 0;
                    if(tokens[idx]==prefix){ if(idx+1>=tokens.size()) return -1; out=tokens[idx+1]; return 2; }
                    if(tokens[idx].rfind(prefix,0)==0){ out=tokens[idx].substr(prefix.size()); return 1; }
                    return 0;
                };
                int used=0;
                if((used=extract("-ISBN=", i, new_isbn))>0){ if(has_isbn){ print_invalid(); goto cont_loop; } has_isbn=true; if(new_isbn.empty()||new_isbn.size()>20||!is_visible_ascii_no_inv(new_isbn)){ print_invalid(); goto cont_loop; } i+=used; continue; }
                if((used=extract("-name=", i, new_name))>0){ if(has_name){ print_invalid(); goto cont_loop; } has_name=true; if(new_name.empty()||new_name.size()>60||!is_visible_ascii_no_quote(new_name)){ print_invalid(); goto cont_loop; } i+=used; continue; }
                if((used=extract("-author=", i, new_author))>0){ if(has_author){ print_invalid(); goto cont_loop; } has_author=true; if(new_author.empty()||new_author.size()>60||!is_visible_ascii_no_quote(new_author)){ print_invalid(); goto cont_loop; } i+=used; continue; }
                if((used=extract("-keyword=", i, new_keyword))>0){ if(has_keyword){ print_invalid(); goto cont_loop; } has_keyword=true; if(new_keyword.empty()||new_keyword.size()>60||!is_visible_ascii_no_quote(new_keyword)){ print_invalid(); goto cont_loop; } {
                        if(!new_keyword.empty()){
                            unordered_set<string> segs; string seg; bool dup=false; for(size_t j=0;j<=new_keyword.size();++j){ if(j==new_keyword.size()||new_keyword[j]=='|'){ if(seg.empty()){ dup=true; break; } if(!segs.insert(seg).second){ dup=true; break; } seg.clear(); } else seg.push_back(new_keyword[j]); }
                            if(dup){ print_invalid(); goto cont_loop; }
                        }
                    }
                    i+=used; continue; }
                if((used=extract("-price=", i, *(new string())))!=0){ // need separate handling to avoid leak
                    string pv;
                    used=extract("-price=", i, pv);
                    if(used<=0){ print_invalid(); goto cont_loop; }
                    if(has_price){ print_invalid(); goto cont_loop; }
                    has_price=true; try{ new_price=stod(pv); } catch(...){ print_invalid(); goto cont_loop; } if(new_price<0){ print_invalid(); goto cont_loop; } i+=used; continue; }
                // no recognized option
                print_invalid(); goto cont_loop;
            }
            {
                auto &cur = books[stack.back().selectedISBN];
                if(has_isbn){ if(new_isbn==cur.ISBN){ print_invalid(); goto cont_loop; } if(books.count(new_isbn)){ print_invalid(); goto cont_loop; } }
                if(has_isbn){
                    // change key in map
                    Book nb=cur; nb.ISBN=new_isbn; books.erase(cur.ISBN); books[new_isbn]=nb; stack.back().selectedISBN=new_isbn;
                }
                auto &bk=books[stack.back().selectedISBN];
                if(has_name){ if(new_name.empty()){ print_invalid(); goto cont_loop; } bk.name=new_name; }
                if(has_author){ if(new_author.empty()){ print_invalid(); goto cont_loop; } bk.author=new_author; }
                if(has_keyword){ if(new_keyword.empty()){ print_invalid(); goto cont_loop; } bk.keyword=new_keyword; }
                if(has_price){ bk.price = floor(new_price*100+0.5)/100.0; }
                save_books(books);
            }
            cont_loop:
            ;
        }
        else if(cmd=="import"){
            // import [Quantity] [TotalCost]
            if(tokens.size()!=3){ print_invalid(); continue; }
            if(!require_priv(3)){ print_invalid(); continue; }
            if(stack.empty()||stack.back().selectedISBN.empty()){ print_invalid(); continue; }
            string qs=tokens[1]; string cs=tokens[2]; if(qs.empty()||!all_of(qs.begin(),qs.end(),::isdigit)){ print_invalid(); continue; }
            long long q=stoll(qs); if(q<=0){ print_invalid(); continue; }
            double cost; try{ cost=stod(cs); } catch(...){ print_invalid(); continue; } if(cost<=0){ print_invalid(); continue; }
            auto &bk = books[stack.back().selectedISBN]; bk.stock += q; save_books(books); append_txn(0.0, cost);
        }
        else {
            print_invalid();
        }
    }
    return 0;
}
