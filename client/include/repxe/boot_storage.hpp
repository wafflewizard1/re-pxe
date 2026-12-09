#pragma once
#include <repxe/core.hpp>
namespace repxe {
// Read-only inventory; never loads drivers, changes device state or writes registry.
Json boot_storage_controllers();
}
