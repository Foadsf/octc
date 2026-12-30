% tokens, escapes, replacement, options and lookbehind as in Octave
1;
function s=nopos(s), s=regexprep(s,'position \d+','position N'); end   % PCRE versions count from 0 or from 1
function p(s,q)
  [a,b,te,m,t,n]=regexp(s,q);
  printf("%s | %s :",s,q);
  for i=1:numel(t) printf(" T%s{",mat2str(size(t{i}))); if !isempty(t{i}), printf("'%s',",t{i}{:}); end; printf("} E%s%s",mat2str(size(te{i})),mat2str(te{i})); end
  printf("\n");
  [t,te]=regexp(s,q,'once','tokens','tokenExtents'); printf("   once %s %s %s %s\n",class(t),mat2str(size(t)),mat2str(size(te)),mat2str(te));
end
p('ab','((a))b'); p('ab','((a)b)'); p('ab','(a)()b'); p('ab','(a)()()b'); p('ab','(x)?ab'); p('ab','(x)?(a)'); p('ab','(x*)ab'); p('ab','(x*)(a)b');
p('ab','a(x*)b'); p('ab','a(x*)(y*)b'); p('ab','((a)|(b))'); p('aab','(a)+(b)'); p('zab','z((a)(b))'); p('zab','(z)((a)(b))((x)?)'); p('zz','ab'); p('zz','(ab)'); p('ab','ab');
p('zab','z(((a)))b');p('zab','z(a)(?=(b))');
disp(regexprep('zab','z((a))(b)','[$1$2$3]')); disp(regexprep('ab','(x*)(a)(b)','[$1|$2|$3]')); disp(regexprep('zab','z(x)?(a)(b)','[$1|$2|$3]')); disp(regexprep('zab','z(x*)(y*)(a)','[$1|$2|$3]'));
disp(regexprep('ab','(x)?ab','[$1]')); disp(regexprep('abab','(a)|(b)','<$1$2>')); disp(regexprep('ab','a','[$1]')); disp(regexprep('ab','(a)','[$2]')); disp(regexprep('ab','(a)','[$10]'));
x=regexprep('a.b','\.','\n'); disp(double(x)); x=regexprep("a b",'\bb','X'); disp(x); x=regexprep('a b','\<b','X'); disp(x); x=regexprep('a b',{'\bb'},'X'); disp(x)
disp(double(regexprep('ab','b','\t'))); disp(double(regexprep('ab','b','\\t'))); disp(double(regexprep('ab','b',"\\t"))); disp(double(regexprep('ab','b','\$1')));disp(double(regexprep('ab','b',"\\$1")));
n=regexp('ab','(?<x>a)(?<y>q)?','names'); disp(n)
p2='\bc'; disp(regexp('ab cd',p2)); p3=['\b' 'c']; disp(regexp('ab cd',p3)); p4=[p2 ''];disp(regexp('ab cd',p4)); p5=["" '\bc']; disp(regexp('ab cd',p5)); p6=sprintf('%s','\bc'); disp(regexp('ab cd',p6)); p7=strrep('XBc','XB','\b'); disp(regexp('ab cd',p7)); p8={"\\bc"}; disp(regexp('ab cd',p8{1})); p9=num2str('\bc'); disp(regexp('ab cd',p9)); p10=["\\b" 'c'];disp(regexp('ab cd',p10));

disp(regexprep('aaa','a','b','once')); disp(regexprep('aaa','a','b','once','emptymatch')); disp(regexprep('aaa','a','b','emptymatch','once')); disp(regexprep('aaa','a','b','once','ignorecase')); disp(regexprep('aAa','A','b','ignorecase','once')); disp(regexprep('aaa','a','b','once','lineanchors'));disp(regexprep({'aaa','ba'},'a','b','once'));
m=regexp('ab','b*','match','emptymatch'); disp(size(m)); [a,b]=regexp('abbab','b*','start','end','emptymatch'); disp([a;b]); disp(regexprep('abbab','b*','-','emptymatch')); [a,b]=regexp('abbab','b*?','start','end','emptymatch'); disp([a;b]);[a,b]=regexp('abbab','b*|a','start','end','emptymatch'); disp([a;b]);[a,b]=regexp('ab','(?=a)|ab','start','end','emptymatch'); disp([a;b]);
disp(regexp('a b','a b')); disp(regexp('a b','a b','freespacing')); disp(regexp('ab','a b','freespacing')); disp(regexp("ab","a # x\n b",'freespacing')); disp(regexp('ab','a[ ]b|ab','freespacing')); disp(regexp('a b','a\ b','freespacing')); disp(regexp('a b','(?x)a\ b'));disp(regexp('a#b','a#b','freespacing','literalspacing'));

function f(p,varargin)
 try, x=regexp("foo bar aab\n",p,varargin{:}); catch e, x=nopos(strtok(e.message,"\n")); end
 printf("%s :",p); printf(" %s",num2str(x)); printf("\n");
end
f('b$'); f('$','emptymatch'); f('b$','lineanchors'); f("\n$"); f('b\n$'); f('b\Z'); f('b\z'); f('^','emptymatch','lineanchors'); f('b.','dotexceptnewline'); f('b.');
f('(?<=\w)o'); f('(?<!\w)\w'); f('(?<=^|\s)\w'); f('(?<=foo )bar(?= a)'); f('(?<=(?<=f)o)o'); f('(?<!foo )bar'); f('(?<=a|oo )b'); f('\Afoo'); f('\Abar'); f('\Qo b\E'); f('fo(?#x)o'); f('\qa'); f('(?<=o)');f('(?<=o)','emptymatch'); f('a(?=b)|(?<=b)a');
disp(regexprep("ab\ncd",'^.','X','lineanchors')); disp(regexprep("ab\ncd",'.$','X','lineanchors')); disp(regexprep("ab\ncd",'b.','X','dotexceptnewline'));disp(regexprep('1234567','(?<=\d)(?=(\d{3})+$)',',','emptymatch'));
[t,n]=regexp('key=val','(?<=(k)ey)=(\w+)','tokens','names'); disp(t{1});
f('(?i)FOO'); f('(?m)^','emptymatch'); f('(?>o+)o'); f('(?>fo+) '); f('o++ '); f('o*+o'); f('(?>(f)o)(o)'); f('(o)\g{1}'); f('\2(o)(b)'); f('(a)\3'); f('a?'); f('?a'); f('a|*b'); f('(+)'); f('^*a'); f('a{2}{3}'); f('ab\');

try, regexp ("aaa", "a{70000}"), catch e, disp (nopos (e.message)), end
try, regexp ("aaa", "a{3,2}"), catch e, disp (nopos (e.message)), end
disp (size (regexp (repmat ("ab", 1, 200000), "(a|b)*", "match"){1}));
try, regexp (repmat ("a", 1, 40), '(a+|b)*[cd]'), catch e, disp (nopos (e.message)), end
disp(regexp("\n  ab  ",'\>.','start')); disp(regexp("\n  ab  ",'\<.','start')); disp(regexp('a1_ -b','\>','start','emptymatch')); disp(regexp('a1_ -b','\<','start','emptymatch')); disp(regexp('aab{,2}aa','a{,2}','match'));
disp(size(regexp('Parameters of the simulation run without a colon','(\w+\s?)+:','match'))); disp(regexp(repmat('a',1,40),'(a|aa)*c')); disp(regexp('xbay','b.*a')); disp(regexp('xBAy','ba','ignorecase')); disp(regexp('ab','ba'))
