#ifndef __LIST_H__
#define __LIST_H__

#include "Globals.h"

// Contains items from double linked list
template<class tdata>
struct ListItem
{
	tdata data;
	ListItem<tdata>* next = nullptr;
	ListItem<tdata>* prev = nullptr;

	inline ListItem(const tdata& data)
	{
		this->data = data;
		next = prev = nullptr;
	}

	~ListItem()
	{
	}
};

// Manages a double linked list
template<class tdata>
class List
{

public:
	ListItem<tdata>* start = nullptr;
	ListItem<tdata>* end = nullptr;

private:
	unsigned int size;

public:
	// Constructor
	inline List()
	{
		start = end = nullptr;
		size = 0;
	}

	// Destructor
	~List()
	{
		Clear();
	}

	// Get Size
	unsigned int Count() const
	{
		return size;
	}

	// Add new item
	ListItem<tdata>* Add(const tdata& item)
	{
		ListItem<tdata>* dataItem = nullptr;
		dataItem = new ListItem<tdata>(item);

		if (start == nullptr)
		{
			start = end = dataItem;
		}
		else
		{
			dataItem->prev = end;
			end->next = dataItem;
			end = dataItem;
		}

		++size;
		return (dataItem);
	}

	// Deletes an item from the list
	bool Del(ListItem<tdata>* item)
	{
		if (item == nullptr)
		{
			return (false);
		}

		// Now reconstruct the list
		if (item->prev != nullptr)
		{
			item->prev->next = item->next;

			if (item->next != nullptr)
			{
				item->next->prev = item->prev;
			}
			else
			{
				end = item->prev;
			}
		}
		else
		{
			if (item->next)
			{
				item->next->prev = nullptr;
				start = item->next;
			}
			else
			{
				start = end = nullptr;
			}
		}

		RELEASE(item);
		--size;
		return (true);
	}

	// Remove an itrm from the list
	bool Remove(ListItem<tdata>* item)
	{
		if (item == nullptr)
		{
			return (false);
		}

		// Now reconstruct the list
		if (item->prev != nullptr)
		{
			item->prev->next = item->next;

			if (item->next != nullptr)
			{
				item->next->prev = item->prev;
			}
			else
			{
				end = item->prev;
			}
		}
		else
		{
			if (item->next)
			{
				item->next->prev = nullptr;
				start = item->next;
			}
			else
			{
				start = end = nullptr;
			}
		}
		RELEASE(item);
		--size;
		return (true);
	}

	bool DelPtr(ListItem<tdata>* item)
	{
		if (item == nullptr)
		{
			return (false);
		}

		// Now reconstruct the list
		if (item->prev != nullptr)
		{
			item->prev->next = item->next;

			if (item->next != nullptr)
			{
				item->next->prev = item->prev;
			}
			else
			{
				end = item->prev;
			}
		}
		else
		{
			if (item->next)
			{
				item->next->prev = nullptr;
				start = item->next;
			}
			else
			{
				start = end = nullptr;
			}
		}

		RELEASE(item->data);
		RELEASE(item);
		--size;
		return (true);
	}

	// Destroy and free all mem
	void Clear()
	{
		ListItem<tdata>* pData = nullptr;
		ListItem<tdata>* pNext = nullptr;
		pData = start;

		while (pData != nullptr)
		{
			pNext = pData->next;
			RELEASE(pData);
			pData = pNext;
		}

		start = end = NULL;
		size = 0;
	}

	// Destroy and free all mem and node.data ptr
	void ClearPtr()
	{
		ListItem<tdata>* pData = nullptr;
		ListItem<tdata>* pNext = nullptr;
		pData = start;

		while (pData != NULL)
		{
			pNext = pData->next;
			RELEASE(pData->data);
			RELEASE(pData);
			pData = pNext;
		}

		start = end = NULL;
		size = 0;
	}

	// Read/write operator access directly to a position in the list
	tdata& operator[](const unsigned int index)
	{
		long pos;
		ListItem<tdata>* pItem = nullptr;
		pos = 0;
		pItem = start;

		while (pItem != nullptr)
		{
			if (pos == index)
			{
				break;
			}

			++pos;
			pItem = pItem->next;
		}

		return (pItem->data);
	}

	/**
	 * const read operator access directly to a position in the list
	 */
	const tdata& operator[](const unsigned int index) const
	{
		long pos;
		ListItem<tdata>* pItem = nullptr;
		pos = 0;
		pItem = start;

		while (pItem != nullptr)
		{
			if (pos == index)
			{
				break;
			}

			++pos;
			pItem = pItem->next;
		}

		ASSERT(pItem);

		return (pItem->data);
	}

	/**
	 * const read operator access directly to a position in the list
	 */
	const List<tdata>& operator+=(const List<tdata>& otherList)
	{
		ListItem<tdata>* pItem = otherList.start;

		while (pItem != NULL)
		{
			Add(pItem->data);
			pItem = pItem->next;
		}

		return (*this);
	}

	/**
	 * const access to a node in a position in the list
	 */
	const ListItem<tdata>* At(unsigned int index) const
	{
		long pos = 0;
		ListItem<tdata>* pItem = start;

		while (pItem != nullptr)
		{
			if (pos++ == index)
			{
				break;
			}

			pItem = pItem->next;
		}

		return pItem;
	}

	/**
	 * access to a node in a position in the list
	 */
	ListItem<tdata>* At(unsigned int index)
	{
		long pos = 0;
		ListItem<tdata>* pItem = start;

		while (pItem != nullptr)
		{
			if (pos++ == index)
			{
				break;
			}

			pItem = pItem->next;
		}

		return pItem;
	}

	// Sort
	int BubbleSort()
	{
		int ret = 0;
		bool swapped = true;

		while (swapped)
		{
			swapped = false;
			ListItem<tdata>* tmp = start;

			while (tmp != nullptr && tmp->next != nullptr)
			{
				++ret;
				if (tmp->data > tmp->next->data)
				{
					SWAP(tmp->data, tmp->next->data);
					swapped = true;
				}

				tmp = tmp->next;
			}
		}

		return ret;
	}

	/**
	 * returns the first apperance of data as index (-1 if not found)
	 */
	int Find(const tdata& data)
	{
		ListItem<tdata>* tmp = start;
		int index = 0;

		while (tmp != nullptr)
		{
			if (tmp->data == data)
			{
				return (index);
			}

			++index;
			tmp = tmp->next;
		}
		return (-1);
	}

	void InsertAfter(uint position, const List<tdata>& list)
	{
		ListItem<tdata>* pMyList = At(position);
		ListItem<tdata>* pOtherList = list.start;

		while (pOtherList != nullptr)
		{
			ListItem<tdata>* pNewItem = new ListItem<tdata>(pOtherList->data);

			pNewItem->next = (pMyList) ? pMyList->next : nullptr;

			if (pNewItem->next != nullptr)
			{
				pNewItem->next->prev = pNewItem;
			}
			else
			{
				end = pNewItem;
			}

			pNewItem->prev = pMyList;

			if (pNewItem->prev != nullptr)
			{
				pNewItem->prev->next = pNewItem;
			}
			else
			{
				start = pNewItem;
			}

			pMyList = pNewItem;
			pOtherList = pOtherList->next;
		}
	}
};

#endif // LIST_H__