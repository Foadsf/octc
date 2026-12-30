% rounding just below one half and above 2^52; no negative zero in integers; atan2 of integers
1;
function p(f), try, x=f(); printf("%s [%s]: ", class(x), num2str(size(x))); printf("%.17g ", x); printf("\n"); catch e, disp(e.message); end, end
p(@() round([0.49999999999999994 -0.49999999999999994 4503599627370497 -4503599627370497 4503599627370495.5 2.5 -2.5 -0.3 0.5 1e300]))
p(@() int64([0.49999999999999994 4503599627370497 -4503599627370497 9007199254740991 -9007199254740991 4503599627370495.5]))
p(@() uint64([4503599627370497 9007199254740991]))
p(@() int64(4503599627370497)+int64(2))
p(@() int64(4503599627370497)*1)
p(@() int32([0.49999999999999994 -0.3 -0.5 2147483646.5]))
p(@() 1./double(int8(-0.3)))
p(@() 1./double(int8(1)/int8(-5)))
p(@() 1./double(int8(-0)))
p(@() 1./double(-int8(0)))
p(@() 1./double(int8(0)*int8(-1)))
p(@() 1./double(int8(0)*-1))
p(@() 1./double(round(-0.3)))
p(@() sum(int64([4503599627370497 1])))
p(@() mat2str(int64(4503599627370497)))
p(@() atan2(int8([1 2 -3]),int8([2 -1 0])))
p(@() atan2(single(1),int8(2)))
p(@() atan2(single([1 2]),3))
a=int64(4503599627370497); a+=1; disp(a)
a=int64([4503599627370497 1]); a(2)=4503599627370499; disp(a)
fprintf("%d\n", int64(4503599627370497));
x=4503599627370497; printf("%d %d\n", round(x), idivide(int64(x),int64(1)));
