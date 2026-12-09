% numeric.m - numeric classes and special values
a = int32(7) / int32(2)
b = uint8(200) + uint8(100)
c = int8(-100) - int8(100)
d = int16(5) * 2.6
class(d)
e = idivide(int32(7), int32(2))
f = mod(-7, 3)
g = rem(-7, 3)
h = [round(2.5) round(-2.5) fix(-2.7) floor(-2.5) ceil(-2.5)]
k = 1 / 0
l = -1 / 0
m = 0 / 0
isnan([1 NaN 3])
isinf([Inf 1 -Inf])
n = sqrt(-4)
o = abs(3 + 4i)
p = real(2 - 5i)
q = imag(2 - 5i)
r = (1 + 2i) * (3 - 1i)
s = single(1) / 3;
disp(class(s))
t = intmax('int8')
u = intmin('int8')
v = double(intmax('uint8')) + 1
w = 0.1 + 0.2 == 0.3
x = abs(0.1 + 0.2 - 0.3) < eps
y = bitand(12, 10)
z = floor(log10(12345))
aa = 2 ^ 10
bb = 2 ^ -1
cc = (-8) ^ (1/3)
dd = [1 2 3] .^ 2
ee = 10 \ 5
ff = mean([1 2 3 4])
gg = std([2 4 4 4 5 5 7 9])
hh = median([3 1 2])
ii = cumsum(1:5)
jj = prod([1 2 3 4])
kk = sort([3 1 2], 'descend')
[ss, si] = sort([30 10 20])
ll = unique([3 1 2 3 1])
mm = max([1 5; 7 2])
nn = min([4 2 8])
oo = sum([1 2; 3 4])
pp = sum([1 2; 3 4], 2)
qq = numel(primes(30))
rr = isprime(7)
tt = factorial(5)
uu = nchoosek(5, 2)
vv = gcd(12, 18)
ww = lcm(4, 6)
xx = hypot(3, 4)
yy = sign([-2 0 2])
zz = linspace(0, 1, 5)
