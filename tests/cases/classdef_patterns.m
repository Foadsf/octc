% usage patterns: dynamic fields on properties, package classes with static helpers, switch on class()
addpath(fullfile(fileparts(mfilename('fullpath')), 'cdef_patterns'));
t = store.Table(magic(4), 'mm');
t.register('alpha', 1.5);
t.register('beta', 'two');
disp(t.lookup('alpha'))
disp(t.lookup('beta'))
disp(t.meta.alpha)
fn = fieldnames(t.meta);
disp(fn')
t.note(3, 'hello');
t.note(1, 'hi');
disp(t.info.n3.text)
disp(t.info.n1.len)
names = fieldnames(t.info);
disp(numel(names))
disp(t.total())
disp(store.ops.Reduce.describe(t))
disp(store.ops.Reduce.sum_all(t.scaled(2)))
disp(t.at(2, 3))
disp(t.at(:, 1)')
disp(class(t))
disp(isa(t, 'store.Source'))
try
  s = store.Source('x');
catch err
  disp(err.message)
end
[a, b] = store.ops.pair_up(1, 2);
disp([a b])
disp(strcmp(class(t), 'store.Table'))
vals = t.values;
vals(2, :) = [];
t.values = vals;
disp(size(t.values))
t.labels{end+1} = 'one';
t.labels{end+1} = 'two';
disp(numel(t.labels))
disp(t.labels{2})
if isa(t, 'handle') && ismethod(t, 'total') && isprop(t, 'values')
  disp('ok')
end
