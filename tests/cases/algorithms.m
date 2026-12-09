1;
% algorithms.m - classic algorithms exercising loops, growth and recursion
function out = bubble(v)
  n = numel(v);
  for i = 1:n-1
    for j = 1:n-i
      if v(j) > v(j+1)
        tmp = v(j); v(j) = v(j+1); v(j+1) = tmp;
      end
    end
  end
  out = v;
end
function r = gcd_rec(a, b)
  if b == 0
    r = a;
  else
    r = gcd_rec(b, mod(a, b));
  end
end
function p = sieve(n)
  is = true(1, n);
  is(1) = false;
  for i = 2:floor(sqrt(n))
    if is(i)
      is(i*i:i:n) = false;
    end
  end
  p = find(is);
end
function s = rev(str)
  s = str(end:-1:1);
end
function c = collatz_len(n)
  c = 1;
  while n ~= 1
    if mod(n, 2) == 0
      n = n / 2;
    else
      n = 3 * n + 1;
    end
    c = c + 1;
  end
end
function q = quicksort(v)
  if numel(v) <= 1
    q = v;
    return;
  end
  pivot = v(1);
  rest = v(2:end);
  q = [quicksort(rest(rest < pivot)), pivot, quicksort(rest(rest >= pivot))];
end

disp(bubble([5 2 9 1 5 6]))
disp(quicksort([3 6 1 8 2 9 4]))
disp(gcd_rec(1071, 462))
p = sieve(50);
printf("%d primes, last %d\n", numel(p), p(end));
disp(rev('stressed'))
best = 0; arg = 0;
for k = 1:30
  L = collatz_len(k);
  if L > best
    best = L; arg = k;
  end
end
printf("longest collatz under 30: %d (%d steps)\n", arg, best);
acc = [];
for k = 1:10
  acc(end+1) = k ^ 2;
end
disp(sum(acc))
words = {};
for w = {'pear', 'apple', 'fig'}
  words{end+1} = upper(w{1});
end
disp(strjoin(sort(words), ','))
counts = zeros(1, 5);
data = [1 3 3 5 2 3 1];
for d = data
  counts(d) = counts(d) + 1;
end
disp(counts)
fibs = zeros(1, 10);
fibs(1:2) = 1;
for k = 3:10
  fibs(k) = fibs(k-1) + fibs(k-2);
end
disp(fibs)
mat = zeros(3);
for r = 1:3
  for c = 1:3
    mat(r, c) = (r - 1) * 3 + c;
  end
end
disp(mat')
s = 0;
for k = 1:100000
  s = s + 1 / k^2;
end
printf("%.10f\n", s);
