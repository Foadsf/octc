% unique, set operations, ismember, median and interp1 on data with ties, NaN, signed zeros and jumps
1;
function p(varargin), for k=1:numel(varargin), x=varargin{k}; if iscell(x), printf("%s,",x{:}); else, printf("%.17g,",x); end, printf(" [%d %d] ",size(x)); end, printf("\n"); end
rand("state",2); a=round(rand(1,60)*20)-5; b=round(rand(1,25)*20); n=[3 NaN 1 3 NaN -Inf 0 Inf 1]; c={"b","a","b","c","","ab"}; d={"c","zz","b","b"};
for o={"first","last","stable"}, [u,i,j]=unique(a,o{1}); p(u,i(:)',j(:)'); [u,i,j]=unique(n,o{1}); p(u,i(:)',j(:)'); end
[u,i,j]=unique(a'); p(u',i',j'); p(unique(int8([5 3 5 1])),unique("hello"),unique([true false true])); [u,i,j]=unique(c); p(u,i(:)',j(:)');
for f={@union,@intersect,@setdiff}, for q={{a,b},{b,a},{a',b'},{n,[NaN 1 0]},{[NaN 1 0],n},{c,d},{d,c},{a,[]},{[],a},{single(a),b}}, y=f{1}(q{1}{:}); p(y); end, end
[y,i]=setdiff(a,b); p(y,i(:)'); [y,i,j]=intersect(a,b); p(y,i(:)',j(:)'); [y,i,j]=union(a,b); p(y,i(:)',j(:)');
for q={{a,b},{b,a},{n,n},{c,d},{d,c},{"b",c},{"q",c},{5,a},{a,[]},{[],a}}, [t,l]=ismember(q{1}{:}); p(double(t),l); end
p(median(a),median(n),median([4 1 3 2]),median([1 NaN]),median([a(1:20);b(1:20)]),median(reshape(a,6,10)),median(reshape(a,6,10),2)',mode(a));
x=[1 2 3 3 4 6 6 7]; y=[5 1 2 9 4 0 8 3]; q=[0 1 1.5 2 2.999 3 3.5 6 6.5 7 8 NaN];
for m={"linear","nearest"}, p(interp1(x,y,q,m{1}),interp1(x,y,q,m{1},"left"),interp1(x,y,q,m{1},"right"),interp1(x,y,q,m{1},"extrap"),interp1(fliplr(x),fliplr(y),q,m{1}),interp1(x,y,q,m{1},-1)); end
X=[0 1 2.5 4 7]'; Y=[1 2;0 5;3 3;8 1;2 2]; for m={"linear","nearest","previous","next","pchip","spline"}, r=interp1(X,Y,[-1 0 .5 1 2.5 3 6.9 7 9]',m{1}); printf("%.12g,",r); printf(" [%d %d]\n",size(r)); r=interp1(X,Y,[-1 .5 7 9],m{1},"extrap"); printf("%.12g,",r); printf("\n"); end
e={[],[1 2],[1;2],zeros(1,0),zeros(0,1),5,{},{"a"},{"a","b"},{"a";"b"},[1 2;3 4],cell(1,0)};
for f={@union,@intersect,@setdiff}, for i=1:numel(e), for j=1:numel(e), if (iscell(e{i}) && ~iscell(e{j}) && ~isempty(e{j})) || (iscell(e{j}) && ~iscell(e{i}) && ~isempty(e{i})), continue; end, x=f{1}(e{i},e{j}); printf("%s %dx%d,",class(x),size(x)); end, end, printf("\n"); end
s=[]; for k={"b","a","b"}, s=union(s,k); end, p(s); p(union("ab",[99 100]),intersect("abc",98)); try, union({"a"},5), catch e, disp(strtok(e.message,":")); end
