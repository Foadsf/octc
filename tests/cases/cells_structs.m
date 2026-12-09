1;
% cells_structs.m - cell arrays and structs
c = {1, 'two', [3 4 5]}
disp(class(c{2}))
c{end+1} = 'four';
disp(numel(c))
d = c(2:3)
lens = cellfun(@numel, c)
up = cellfun(@(x) upper(x), {'ab', 'cd'}, 'UniformOutput', false)
isnum = cellfun('isempty', {[], 1, ''})
s.name = 'Ada';
s.age = 36;
s
s.tags = {'math', 'code'};
disp(numel(fieldnames(s)))
disp(isfield(s, 'age'))
disp(isfield(s, {'age', 'zzz'}))
fn = 'age';
s.(fn) = s.(fn) + 1;
disp(s.age)
p(1).x = 1;
p(2).x = 5;
p(3).x = 9;
xs = [p.x]
disp(size(p))
q = struct('a', {1, 2, 3});
disp(numel(q))
r = struct('k', 10, 'v', 'val')
r = rmfield(r, 'k');
disp(fieldnames(r))
nested.inner.deep = 42;
nested.inner.list{3} = 'z';
disp(nested.inner.deep)
disp(size(nested.inner.list))
function m = containers_like()
  m = struct();
  m.('key1') = 1;
  m.('key2') = 2;
end
m = containers_like();
keys = fieldnames(m);
for k = 1:numel(keys)
  printf("%s=%d\n", keys{k}, m.(keys{k}));
end
cc = cell(2, 2)
cc{2, 1} = 'x';
disp(iscellstr({'a', 'b'}))
nums = num2cell([1 2 3])
mat = cell2mat({[1 2], [3]; [4 5], [6]})
args = {'%d+%d\n', 1, 2};
fprintf(args{:});
[a, b] = deal(7, 8);
printf("%d %d\n", a, b);
z = {};
z(3) = {5};
disp(size(z))
sa = [struct('v', 1), struct('v', 2)];
disp(arrayfun(@(e) e.v * 2, sa))
