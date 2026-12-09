% display.m - Octave's auto-display formats
a = 0.01
b = 123456
c = 1234567
d = 12345678
e1 = 1e10
f = [1 1000000]
g = [0.5 100]
h = [0.5 1000]
k = [1 NaN 2]
l = [1.5 NaN]
m = [-1 Inf]
n = (1:20) * 1.5
o = 1:30
p = int8([100 -100 5])
q = [true false true]
r = uint16(65535)
s = {}
t = zeros(0, 3)
u = ''
v = {1, 'abc'; [1 2 3], {2}}
w.a = 1;
w.b = 'text';
w.m = [1 2; 3 4];
w
x = struct('f', {1, 2})
y = @(t) t + 1
z = -0.5
aa = [1e-3 1]
bb = 3 + 4i
cc = [1+2i, 3-4i]
dd = single(2.5)
ee = [1; 2; 3]
ff = -[1 2 3]
gg = 100.5
hh = [0.001 0.002]
format long
pi
1/3
format short
pi
