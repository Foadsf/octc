% vector and Frobenius norms to the last digit, scaling, Inf and NaN
1;
function p(f), try, x=f(); printf("%s [%s]: ", class(x), num2str(size(x))); printf("%.17g ", x); printf("\n"); catch e, disp(e.message); end, end
p(@() norm([1 2+3i 3],1))
p(@() norm([1 2+3i 3],2))
p(@() norm([1 2+3i 3],Inf))
p(@() norm([1 2+3i 3;4 5 6],"fro"))
p(@() norm(single([1 2.5 3]),2))
p(@() norm(single([1.1 2.5 3.7;4 5 6]),"fro"))
p(@() norm([1 2;3 4],1))
p(@() norm([1 NaN;3 4],1))
p(@() norm([1 NaN;3 4],Inf))
p(@() norm([1 NaN;3 4],"fro"))
p(@() norm([1 Inf;3 4],"fro"))
p(@() norm([0 0 0],2))
p(@() norm([1e-200 1e-200]))
p(@() norm([1e-310 1e-310]))
p(@() norm([0.1 0.2 0.3]))
p(@() norm([0.3 0.2 0.1]))
p(@() norm((1:7)/7))
p(@() norm((mod((1:50)*37,101)/101)))
p(@() norm((mod((1:50)*37,101)/101)+1i*(mod((1:50)*53,97)/97)*3))
p(@() norm(reshape((mod((1:50)*37,101)/101),5,10),"fro"))
rand("seed",3);
for k=1:150
  n = 2+floor(rand*40); m = 1+floor(rand*3); v = round(rand(m,n)*1000)/10; w=v.*10.^floor(rand(m,n)*9-4); 
  printf("%.17g %.17g %.17g %.17g %.9g %.17g %.17g\n", norm(w(1,:)), norm(w(1,:)'), norm(v,"fro"), norm(w,"fro"), norm(single(w(1,:))), norm(w(1,:)+1i*v(1,:)), norm(w+1i*v,"fro"));
end
