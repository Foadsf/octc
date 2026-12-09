% basics.m - scalars, matrices, display, control flow
x = 5
y = -3.5
z = pi
a = [1 2 3]
b = [1 -2; 30 4]
c = [1.5 2.25; -3 4]
e = []
s = 'hello'
t = true
v = 1:5;
total = 0;
for k = v
  total = total + k;
end
printf("total=%d\n", total);
i = 0;
while i < 3
  i++;
end
disp(i)
if total > 10 && i == 3
  disp('both')
elseif total > 100
  disp('big')
else
  disp('neither')
end
m = zeros(2,3);
m(2,3) = 7;
m(1,:) = [1 2 3];
disp(m)
w = a';
fprintf('%d\n', size(w));
q = a .* 2 + 1
r = a * a'
names = {'alpha', 'beta'};
for n = 1:numel(names)
  fprintf('%s:%d\n', names{n}, length(names{n}));
end
