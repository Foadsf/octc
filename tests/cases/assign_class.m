% x(i) = v keeps the class of x, except for values that x cannot hold
1;
function c(v), printf("%s [%s] ",class(v),num2str(size(v))); disp(v); end
function t(f), try, f(); catch q, disp(q.message); end, end
function a(v,i,x), v(i)=x; c(v); end
function a2(v,i,j,x), v(i,j)=x; c(v); end
t(@() a([true false],2,NaN)); t(@() a([true false],2,1i)); t(@() a([true false],2,1+0i)); t(@() a([true false],2,[1 2])); t(@() a([true false],[1 2],[0 5])); t(@() a([true false],2,'0')); t(@() a([true false],2,0.5)); t(@() a(true,1,2)); t(@() a(true,1,NaN)); t(@() a(true,1,3i)); t(@() a(true,3,1i)); t(@() a(logical([]),2,5)); t(@() a(logical([]),1,1)); t(@() a(false(0,3),1,1)); t(@() a([true false],4,[])); t(@() a([true false],':',3)); t(@() a([true false],1:2,uint8([3 0])));
t(@() a2(true(2),1,1,0)); t(@() a2(true(2),3,3,7)); t(@() a2(true(2),1,':',[0 2])); t(@() a2(true(2),1,':',int8([0 2]))); t(@() a2(true(2),1,':',[NaN 2])); t(@() a2(true(2),1,1,i)); v=true(2,2,2); v(1,1,2)=0; c(v);
s.m=false(1,3); s.m(2)=1; c(s.m); k={false(1,2)}; k{1}(2)=1; c(k{1}); w=[true false]; w(2)+=1; c(w); w(1)=w(1)+1; c(w); x=[true false]; x(:)=5; c(x); y=[1 2]; y(2)=true; c(y); z='ab'; z(2)=65; c(z); z='ab'; z(2)=true; c(z); u=int8([1 2]); u(2)=true; c(u); u=single([1 2]); u(2)=true; c(u); z='ab'; z(2)=int8(66); c(z); z='ab'; z(2)=single(66); c(z); u=int8([1 2]); u(2)='a'; c(u); y=[1 2]; y(2)='a'; c(y); y=[1 2]; y(2)=single(3); c(y); y=[1 2]; y(2)=int8(3); c(y); u=single([1 2]); u(1)=int8(3); c(u); u=single([1 2]); u(1)=2.5; c(u); u=int8([1 2]); u(1)=2.5; c(u); u=int8([1 2]); u(1)=single(2.5); c(u); u=single([1 2]); u(1)='a'; c(u);
t(@() a(int8([1 2]),1,int16(3))); t(@() a(int8([1 2]),1,1i)); t(@() a('ab',1,1i)); z='ab'; z(3)=0; c(double(z)); y=zeros(1,2); y(:)='ab'; c(y); z='abc'; z([1 2])=[65 66]; c(z); y=1; y(2)=true; c(y); z='a'; z(2)=66; c(z); y=true; y(1)=2; c(y); y=true; y(:)=2; c(y); b=false(2,2); b(2,:)=1; c(b); b=false(2,2); b(:,1)=[1;1]; c(b); b=false(1,3); b([1 3])=1; c(b); b=false(1,3); b(logical([1 0 1]))=1; c(b);

N={"logical","char","double","single","int8"}; V={true,'A',2.5,single(3.5),int8(-3),NaN,-1,single(NaN),65};
for b=1:5
  if b==1, B={[true false],logical([])}; elseif b==2, B={'ab',''}; else B={cast([1 2],N{b}),cast([],N{b})}; end
  for q=1:2, for r=1:numel(V), for g=1:2
    x=B{q};
    try
      if g==1, x(1)=V{r}; else x(3)=V{r}; end
      printf("%s ",class(x)); printf("%g,",double(x)); printf("\n");
    catch e, disp(e.message); end
  end, end, end
end
% a new variable takes the class of the value, an empty double array stays double, 0x0 fields act like new variables
clear n1; n1(2)=int8(3); disp(class(n1)); n2=[]; n2(2)=int8(3); disp(class(n2)); s.x=[]; s.x(2)=true; disp(class(s.x)); k={[]}; k{1}(1)='a'; disp(class(k{1}));
% only a literal [] deletes
e=[]; q=[1 2]; try, q(1)=e; disp(q); catch r, disp(r.message); end, q(1)=''; disp(q); try, q(5)=[]; catch r, disp(r.message); end, q=magic(3); try, q(4,:)=[]; catch r, disp(r.message); end
k={1,2}; k(1)=5; k(3)='abc'; disp(k); k(2)=[]; disp(size(k)); k(1)=e; disp(size(k));
m=false(1,4); m(2)=1; v=10:13; disp(v(m));
