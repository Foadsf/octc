% sums, sorting, extremes, square roots, squares, cubes and reciprocals agree with Octave to the last bit (other powers depend on
% the C library's exp, log and cos)
1;
function h(n,x), x=double(full(x(:)))+0; if ~isreal(x), x=[real(x);imag(x)]; end, x(isnan(x))=NaN; u=typecast(x,"uint32"); m=0; for k=1:numel(u), m=mod(m*31+double(u(k)),4294967291); end, printf("%s %d %.0f\n",n,numel(x),m); end
function all8(t,Z), W=Z*3+1; C=complex(Z,W);
 h([t " sqrt"],sqrt(Z)); h([t " sqrta"],sqrt(abs(Z))); h([t " isnan"],isnan(Z)); h([t " isinf"],isinf(Z)); h([t " isfinite"],isfinite(Z));
 for d=1:3, h([t " sum"],sum(Z,d)); h([t " any"],any(Z,d));
 if d<3, h([t " all"],all(Z,d)); end
 h([t " cumsum"],cumsum(Z,d)); [m,i]=max(Z,[],d); h([t " max"],[m(:);i(:)]); [m,i]=min(Z,[],d); h([t " min"],[m(:);i(:)]); end
 h([t " max2"],max(Z,W)); h([t " min2"],min(Z,W)); h([t " maxs"],max(Z,.3)); h([t " mins"],min(.3,Z)); h([t " maxn"],max(Z,NaN)); 
 for d=1:2, for c={"ascend","descend"}, [q,i]=sort(Z,d,c{1}); h([t " sort " c{1}],[q(:);i(:)]); h([t " sort1 " c{1}],sort(Z,d,c{1})); end, end
 for e=[2 3 -1 0], h(sprintf("%s .^%g",t,e),Z.^e); end, for e=[2 3 -1 4 -2 0], h(sprintf("%s C.^%g",t,e),C.^e); end
 if ~any(isnan(Z(:))), h([t " not"],~Z); h([t " notC"],~C); end
end
rand("state",5); randn("state",5);
A=round(randn(23,17)*3); B=randn(40,33); N=B; N([3 77 200 1000])=NaN; N(5)=Inf; N(9)=-Inf; N(:,4)=NaN; Q=reshape(randn(1,60),3,4,5); 
all8("int",A); all8("real",B); all8("nan",N); all8("nd",Q); all8("row",B(1,:)); all8("col",B(:,1)); all8("scalar",2.5); all8("neg",-2.5); all8("empty",zeros(0,3)); all8("e",[]); all8("z",[0 -0 1 0 -0]);
M=max(-4,min(4,round(B(1:4,1:4)*2)))/2;  % products of these are exact, with or without fused multiply-add
for n=1:9, h(sprintf("M^%d",n),M^n); end, h("sort big",sort(randn(5000,1))); [q,i]=sort(round(randn(5000,1)*50)); h("sort big i",i); h("0C",complex([0 0 0],[0 0 0]).^[2 -1 0]);
