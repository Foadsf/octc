% median by selection: ties, sorted input, NaN, Inf, classes
1;
function p(f), try, x=f(); printf("%s [%s]: ", class(x), num2str(size(x))); printf("%.17g ", x); printf("\n"); catch e, disp(e.message); end, end
rand("seed",5); randn("seed",5);
for k=1:120
  n = floor(rand*300)+1; v=(round(randn(n,1)*5)+0.5)/ (1+mod(k,3))+0; w=randn(1,n); s=sort(v); m=[1:n n:-1:1]; o=repmat([1 2],1,n); q=[Inf -Inf w];
  printf("%.17g %.17g %.17g %.17g %.17g %.17g %.17g\n", median(v), median(w), median(s), median(m), median(o), median(q), median(flipud(s)));
end
x=reshape(round(randn(1,600)*9)+0.25,20,30); printf("%.17g ", median(x), median(x,2)); disp("")
printf("%.17g ", median([Inf -Inf]), median([Inf Inf 1 2]), median([1 NaN 2]), median([]), median(5), median([1 NaN 3],"omitnan")); disp("")
p(@() median(int8([100 101])))
p(@() median(int8([100 101]),"double"))
p(@() median(int8([-100 -101 3])))
p(@() median(int8([-100 -101])))
p(@() median(uint8([250 253])))
p(@() median(single([100 101])))
p(@() median(single([100 101]),"double"))
p(@() median([true false]))
p(@() median([true false],"double"))
p(@() median([true false true]))
p(@() median([true false;true true]))
p(@() median(int64([2^53 2^53+2])))
p(@() median("ab"))
p(@() median(int8([])))
p(@() median(single([])))
p(@() median(int8([1 2;3 4]),2))
p(@() median(single([1 NaN 3])))
