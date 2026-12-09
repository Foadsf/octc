% uitable interaction through octc's hidden __gui_inject__ hook (octc only: real Octave has no such hook).
% Table at [20 20 480 320] in a 520x360 figure. Row height and the row-name column follow the system font,
% so cell centres are measured by probing clicks instead of assumed.
f = figure('Visible', 'off', 'Position', [100 100 520 360]);
d = {'Alpha', 1.5, true, 'x'; 'Beta', 22, false, 'y'; 'Gamma', 3, true, 'x'; 'Delta', 4.25, false, 'y'};
sel = @(s, e) setappdata(0, 'tbl_sel', e.Indices);
edt = @(s, e) setappdata(0, 'tbl_edit', {e.Indices, e.PreviousData, e.EditData, e.NewData, e.Error, e.EventName});
t = uitable(f, 'Data', d, 'Position', [20 20 480 320], 'ColumnName', {'Name', 'Value', 'On', 'Pick'}, ...
  'ColumnEditable', true, 'ColumnFormat', {'char', 'numeric', 'logical', {'x', 'y', 'z'}}, ...
  'CellSelectionCallback', sel, 'CellEditCallback', edt);
% the selection callback fires on changes only, so each probe first selects all from the corner.
% header clicks select a whole column: find each column's x range on the header strip
xs = cell(1, 4);
for x = 40:499
  __gui_inject__(f, 'mousedown', 22, 26); __gui_inject__(f, 'mouseup', 22, 26);   % corner: select all
  setappdata(0, 'tbl_sel', []);
  __gui_inject__(f, 'mousedown', x, 26); __gui_inject__(f, 'mouseup', x, 26);
  s = getappdata(0, 'tbl_sel');
  if (size(s, 1) == 4 && all(s(:, 2) == s(1, 2))), xs{s(1, 2)}(end + 1) = x; end
end
% single clicks in the numeric column select one cell: find each row's y range
ys = cell(1, 4);
x2 = mean(xs{2});
for y = 21:339
  __gui_inject__(f, 'mousedown', 22, 26); __gui_inject__(f, 'mouseup', 22, 26);   % corner: select all
  setappdata(0, 'tbl_sel', []);
  __gui_inject__(f, 'mousedown', x2, y); __gui_inject__(f, 'mouseup', x2, y);
  s = getappdata(0, 'tbl_sel');
  if (isequal(size(s), [1 2]) && s(2) == 2 && s(1) <= 4), ys{s(1)}(end + 1) = y; end
end
assert(all(cellfun(@numel, xs) > 10) && all(cellfun(@numel, ys) > 8));
cxs = cellfun(@mean, xs); cys = cellfun(@mean, ys);
cx = @(c) round(cxs(c));
cy = @(r) round(cys(r));
rh = cys(2) - cys(1);

% click selects a cell and reports its indices
__gui_inject__(f, 'mousedown', cx(2), cy(2)); __gui_inject__(f, 'mouseup', cx(2), cy(2));
assert(isequal(getappdata(0, 'tbl_sel'), [2 2]));

% arrow keys move the selection, shift extends it
__gui_inject__(f, 'key', 'downarrow');
assert(isequal(getappdata(0, 'tbl_sel'), [3 2]));
__gui_inject__(f, 'key', 'rightarrow', '', 1);
assert(isequal(getappdata(0, 'tbl_sel'), [3 2; 3 3]));

% header click selects the whole column
__gui_inject__(f, 'mousedown', cx(2), 26); __gui_inject__(f, 'mouseup', cx(2), 26);
assert(isequal(getappdata(0, 'tbl_sel'), [(1:4)' 2*ones(4, 1)]));

% typing edits the numeric cell: Return commits
__gui_inject__(f, 'mousedown', cx(2), cy(3)); __gui_inject__(f, 'mouseup', cx(2), cy(3));
__gui_inject__(f, 'key', '8', '8');
__gui_inject__(f, 'key', '5', '5');
__gui_inject__(f, 'key', 'return', '');
ev = getappdata(0, 'tbl_edit');
assert(isequal(ev{1}, [3 2]) && ev{2} == 3 && ev{3} == 85 && ev{4} == 85 && isempty(ev{5}) && strcmp(ev{6}, 'CellEdit'));
dd = get(t, 'Data');
assert(dd{3,2} == 85 && ischar(dd{3,1}) && dd{1,2} == 1.5);

% invalid numeric input reports an error and keeps the value
__gui_inject__(f, 'mousedown', cx(2), cy(1), 1, 2);   % double click starts editing
__gui_inject__(f, 'mouseup', cx(2), cy(1));
__gui_inject__(f, 'key', 'q', 'q');
__gui_inject__(f, 'key', 'return', '');
ev = getappdata(0, 'tbl_edit');
assert(~isempty(ev{5}) && ev{4} == 1.5);
assert(get(t, 'Data'){1,2} == 1.5);

% text cells stay text
__gui_inject__(f, 'mousedown', cx(1), cy(2), 1, 2); __gui_inject__(f, 'mouseup', cx(1), cy(2));
__gui_inject__(f, 'key', 'Z', 'Z');
__gui_inject__(f, 'key', 'return', '');
assert(strcmp(get(t, 'Data'){2,1}, 'Z'));

% clicking the checkbox toggles it
__gui_inject__(f, 'mousedown', cx(3), cy(2)); __gui_inject__(f, 'mouseup', cx(3), cy(2));
ev = getappdata(0, 'tbl_edit');
assert(islogical(ev{4}) && ev{4} == true && ev{2} == false);
assert(get(t, 'Data'){2,3} == true);

% popup column: click opens the list, the item row picks a value
__gui_inject__(f, 'mousedown', cx(4), cy(1)); __gui_inject__(f, 'mouseup', cx(4), cy(1));
yz = round(cys(1) + 3 * rh - rh / 4);   % third list item, below the cell
__gui_inject__(f, 'mousedown', cx(4), yz); __gui_inject__(f, 'mouseup', cx(4), yz);
assert(strcmp(get(t, 'Data'){1,4}, 'z'));

% a non-editable column rejects edits
set(t, 'ColumnEditable', [false true true true]);
setappdata(0, 'tbl_edit', []);
__gui_inject__(f, 'mousedown', cx(1), cy(3), 1, 2); __gui_inject__(f, 'mouseup', cx(1), cy(3));
__gui_inject__(f, 'key', 'Q', 'Q'); __gui_inject__(f, 'key', 'return', '');
assert(isempty(getappdata(0, 'tbl_edit')) && strcmp(get(t, 'Data'){3,1}, 'Gamma'));

% many rows scroll with the wheel
set(t, 'Data', num2cell((1:100)' * [1 2 3 4]));
__gui_inject__(f, 'wheel', cx(2), cy(2), -2);
print(f, '-dpng', '-r72', [tempname() '.png']);
close(f);
disp('PASS: gui_table_events');
