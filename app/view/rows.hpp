#pragma once

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QVariant>

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

namespace view {

// A list for QML. Give it the whole list each time, and it works out which rows are
// new, gone or different, so that a view neither jumps nor starts again.
template <typename Row> class Rows final : public QAbstractListModel {
public:
  struct Role {
    QByteArray name;
    std::function<QVariant(const Row&)> get;
  };
  // isSame is whether two are about the same thing, even if something about it changed.
  Rows(std::vector<Role> roles, std::function<bool(const Row&, const Row&)> isSame)
      : roles_{std::move(roles)}, isSame_{std::move(isSame)} {}

  [[nodiscard]] const std::vector<Row>& rows() const { return rows_; }

  void set(const std::vector<Row>& next) {
    const auto contains = [&](const std::vector<Row>& rows, const Row& row) {
      return std::ranges::any_of(rows, [&](const auto& each) { return isSame_(each, row); });
    };
    for (std::size_t at = 0; at < next.size() || at < rows_.size();) {
      const int row = static_cast<int>(at);
      if (at < rows_.size() && !contains(next, rows_[at])) {
        beginRemoveRows({}, row, row);
        rows_.erase(rows_.begin() + row);
        endRemoveRows();
        continue;
      }
      if (at >= rows_.size() || !isSame_(rows_[at], next[at])) {
        if (contains(rows_, next[at])) { // The order changed, which is rare.
          beginResetModel();
          rows_ = next;
          endResetModel();
          return;
        }
        beginInsertRows({}, row, row);
        rows_.insert(rows_.begin() + row, next[at]);
        endInsertRows();
      } else if (!(rows_[at] == next[at])) {
        rows_[at] = next[at];
        emit dataChanged(index(row), index(row));
      }
      ++at;
    }
  }

  [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
  }
  [[nodiscard]] QVariant data(const QModelIndex& at, const int role) const override {
    const auto number = static_cast<std::size_t>(role - Qt::UserRole);
    return at.isValid() && role >= Qt::UserRole && number < roles_.size()
               ? roles_[number].get(rows_[static_cast<std::size_t>(at.row())])
               : QVariant{};
  }
  [[nodiscard]] QHash<int, QByteArray> roleNames() const override {
    QHash<int, QByteArray> names;
    for (std::size_t role = 0; role < roles_.size(); ++role) {
      names.insert(Qt::UserRole + static_cast<int>(role), roles_[role].name);
    }
    return names;
  }

private:
  const std::vector<Role> roles_;
  const std::function<bool(const Row&, const Row&)> isSame_;
  std::vector<Row> rows_;
};

} // namespace view
