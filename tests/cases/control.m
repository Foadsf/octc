1;
% control.m - control flow and indexing
function i = sub2ind_like(sz, r, c)
  i = (c - 1) * sz(1) + r;
end
function r = classify(x)
  switch x
    case 1
      r = 'one';
    case {2, 3}
      r = 'two-or-three';
    otherwise
      r = 'other';
  end
end
function r = color(name)
  switch lower(name)
    case 'red'
      r = 1;
    case {'green', 'blue'}
      r = 2;
    otherwise
      r = 0;
  end
end
printf("%s %s %s\n", classify(1), classify(3), classify(9));
printf("%d %d %d\n", color('RED'), color('blue'), color('x'));
k = 0;
do
  k += 2;
until k >= 7
disp(k)
total = 0;
for i = 1:10
  if mod(i, 2) == 0
    continue;
  end
  if i > 7
    break;
  end
  total = total + i;
end
disp(total)
v = [5 3 8 1 9 2];
disp(v(v > 4))
disp(find(v > 4))
v(v < 3) = 0
v(end) = []
v(end+1) = 100
disp(any(v > 50))
disp(all(v >= 0))
x = [];
if isempty(x) || x(1) == 0
  disp('short-circuit ok');
end
A = magic(4);
disp(A(2:3, [1 end]))
disp(A(end, end))
disp(A(:)')
B = A;
B(:, 2) = [];
disp(size(B))
n = 0;
while true
  n = n + 1;
  if n >= 4, break; end
end
disp(n)
for col = [1 2; 3 4]
  disp(col')
end
for e = {}
  disp('never');
end
s = 0;
for i = 10:-3:1
  s = s + i;
end
disp(s)
r = 0:0.25:1
m = reshape(1:6, 2, 3)
m(:, end+1) = [7; 8]
idx = sub2ind_like(size(m), 2, 3);
disp(m(idx))
z = 1:5;
z([1 3]) = [10 30]
l = logical([1 0 1]);
w = [7 8 9];
disp(w(l))
cnt = 0;
for a = 1:3
  for b = 1:3
    if b > a, break; end
    cnt = cnt + 1;
  end
end
disp(cnt)
