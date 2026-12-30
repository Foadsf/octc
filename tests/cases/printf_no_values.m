% the output stops at the first conversion without a value
1;
function p(x), printf("[%s]\n", strrep(strrep(x,"\n",'\n'),"\t",'\t')); end
c={};
p(sprintf("%s\n")); p(sprintf("%d\n")); p(sprintf("hello %d\n")); p(sprintf("hello %d\n",c{:})); p(sprintf("hello %d\n",[])); p(sprintf("%s|%d|\n",[],[])); p(sprintf("%s|%d|\n",'')); p(sprintf("%5d|")); p(sprintf("%5s|")); p(sprintf("%5s|",[])); p(sprintf("%5d|",[]));
p(sprintf("%%")); p(sprintf("%% %d|")); p(sprintf("%c|")); p(sprintf("%s|",{}{:},1)); p(sprintf("%d,%d;",1,2,3)); p(sprintf("%d,%d;",[])); p(sprintf("%d,%d;",[],1)); p(sprintf("a%d,b%d;",1)); p(sprintf("%s,%s;",'',1)); p(sprintf("%s,%s;",'','x')); p(sprintf("%x|%f|%g|",[]));
f=@() sprintf("%d|"); p(f());
fprintf("%d\n"); fprintf("A %s\n"); fprintf(1,"B %s\n"); fprintf("%s\n",""); fprintf("C\n"); fprintf('D %d\n'); fprintf('\n'); disp(sprintf("%s and %s")); 
warning("w %d"); try, error("e %d x"); catch e, disp(e.message), end; try, error("e %d x\n"); catch e, disp(e.message), end;  try, error("id:x","e %d x"); catch e, disp(e.message), end; try, error("e %d x",[]); catch e, disp(e.message), end


pt=["\\b" 99]; disp(regexp('ab cd',pt)); pt=["\\b";"cd"]; pt=pt(1,:); disp(regexp('ab cd',pt)); pt=["\\b";'cd']; pt=pt(1,:); disp(regexp('ab cd',pt)); pt=["\\b" ""]; disp(regexp('ab cd',pt)); pt=["\\b" '']; disp(regexp('ab cd',pt)); pt=["\\b" []]; disp(regexp('ab cd',pt)); pt=[[] "\\b"]; disp(regexp('ab cd',pt)); pt=strcat("\\b","c"); disp(regexp('ab cd',pt)); pt=strcat("\\b",'c'); disp(regexp('ab cd',pt)); pt=cstrcat("\\b","c"); disp(regexp('ab cd',pt)); pt=sprintf("\\bc"); disp(regexp('ab cd',pt)); pt=strrep("\\bx",'x','c'); disp(regexp('ab cd',pt)); pt=lower("\\bc"); disp(regexp('ab cd',pt));pt=strtrim(" \\bc "); disp(regexp('ab cd',pt)); x={"\\bc",'\bc'}; disp(regexp('ab cd',x{1})); pt="\\bc"; pt(end+1)='d'; disp(regexp('ab cd',pt)); pt=regexprep("\\bx","x","c"); disp(regexp('ab cd',pt)); pt=num2str("\\bc"); disp(regexp('ab cd',pt)); pt=char("\\bc"); disp(regexp('ab cd',pt)); pt=char(double("\\bc")); disp(regexp('ab cd',pt)); pt=repmat("\\bc",1,1); disp(regexp('ab cd',pt)); pt=horzcat("\\b","c"); disp(regexp('ab cd',pt)); pt=["\\b","c",'']; disp(regexp('ab cd',pt)); pt=strjoin({"\\b","c"},''); disp(regexp('ab cd',pt)); pt=toupper("\\bc"); disp(regexp('ab CD',pt));
printf("[%5d|%-5d|%5s|%-5s|%5f|%5c|%5x|%05d]\n",[],[],[],[],[],[],[],[]); printf("[%5.2f]\n",[]); printf("[%.3s]\n",[]); printf("%d %s\n",[],'abc'); printf("%s=%d\n",'a',[]); printf("%s=%d\n",'a',[],'b',2); printf("%5d|%5d|\n",[],7);
